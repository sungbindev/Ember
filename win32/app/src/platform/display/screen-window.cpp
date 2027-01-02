/*
 * ------------------------------------------------------------------------
 * 名称：screen-window.cpp
 * 说明：运行画面子窗口的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-20
 * 备注：设备丢失（显卡驱动重置、拔掉显卡）时下一次 render 重新创建设备与全部资源，帧纹理由下一帧补上。
 * ------------------------------------------------------------------------
 */

#include "platform/display/screen-window.hpp"

#include <windows.h>

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>

#include "platform/display/screen-shaders.hpp"
#include "shared/i18n/i18n.hpp"
#include "shared/screen/crt-geometry.hpp"
#include "shared/skin/skin-config.hpp"

namespace ember::win32::platform {

using ::ember::i18n::tr;
using ::ember::i18n::trf;

namespace {

using Microsoft::WRL::ComPtr;

constexpr wchar_t kWindowClass[] = L"EmberScreenWindow";

/** 毛玻璃模糊的内圈半径（设备像素），外圈是它的两倍。 */
constexpr float kGlassBlurRadius = 5.0f;

/**
 * 扫描线的参数（见 screen.hlsl）：暗隙深度、暗隙宽窄指数（越大越窄）、横向晕开（0 到 1）、
 * 荣光点深度、光束随亮度变宽的程度、亮度补偿（补回暗隙与荣光点平均压暗的那一点）。
 */
struct ScanlineProfile {
  float depth;
  float power;
  float blur;
  float mask;
  float bloom;
  float gain;
};
/** 柔和：暗隙浅而宽，略带横向柔化，没有荣光点。 */
constexpr ScanlineProfile kSoftScanlines{0.45f, 1.0f, 0.5f, 0.0f, 0.5f, 1.20f};
/** 标准：暗隙较深，横向清晰，没有荣光点；显像管在不支持 Direct3D 10 的设备上也退回到它。 */
constexpr ScanlineProfile kStandardScanlines{0.60f, 1.5f, 0.0f, 0.0f, 0.5f, 1.23f};
/** NTSC：线较粗、暗隙较深，横向晕开（复合视频的色彩晕开），带荣光点。 */
constexpr ScanlineProfile kNtscScanlines{0.55f, 1.5f, 1.0f, 0.20f, 0.5f, 1.40f};
/** PAL：线较细、暗隙窄而清楚，横向清晰，带荣光点。 */
constexpr ScanlineProfile kPalScanlines{0.65f, 2.5f, 0.0f, 0.20f, 0.4f, 1.40f};

/** 电视效果对应的扫描线参数（不含关；显像管退回时用标准）。 */
const ScanlineProfile& profileOf(shared::TvEffect effect) {
  switch (effect) {
    case shared::TvEffect::ScanlinesSoft: return kSoftScanlines;
    case shared::TvEffect::Ntsc: return kNtscScanlines;
    case shared::TvEffect::Pal: return kPalScanlines;
    default: return kStandardScanlines;
  }
}

/** 顶点：位置（标准化设备坐标）与纹理坐标。 */
struct Vertex {
  float x;
  float y;
  float u;
  float v;
};

/** 电视皮肤的指示灯：方形的圆角半径取短边的这个比例；光晕的范围取灯短边的这么多倍。 */
constexpr double kSquareLedRounding = 0.18;
constexpr float kGlowFalloffPerDiameter = 3.0f;
/** 指示灯熄灭时的不透明度，亮时是 1；亮时光晕的强度。 */
constexpr float kLedOffOpacity = 0.85f;
constexpr float kLedGlowAmount = 0.5f;

}  // namespace

struct ScreenWindow::Impl {
  HWND hwnd{nullptr};
  HWND parent{nullptr};
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<IDXGISwapChain> swapChain;
  ComPtr<ID3D11RenderTargetView> renderTarget;
  ComPtr<ID3D11VertexShader> vertexShader;
  ComPtr<ID3D11PixelShader> pixelShader;
  ComPtr<ID3D11PixelShader> greenShader;
  ComPtr<ID3D11PixelShader> grayShader;
  ComPtr<ID3D11PixelShader> glassShader;
  ComPtr<ID3D11PixelShader> scanlineShader;
  ComPtr<ID3D11Buffer> scanlineConstants;
  /** 电视皮肤的曲面画面、机壳受光、弧形玻璃与电源指示灯着色器。 */
  ComPtr<ID3D11PixelShader> skinWarpShader;
  ComPtr<ID3D11PixelShader> bezelShader;
  ComPtr<ID3D11PixelShader> decorationShader;
  ComPtr<ID3D11PixelShader> skinLedShader;
  ComPtr<ID3D11Buffer> decorationConstants;
  /** 显像管（曲面）着色器：着色器模型 4，只在设备功能级别不低于 10_0 时创建。 */
  ComPtr<ID3D11PixelShader> crtShader;
  ComPtr<ID3D11Buffer> crtConstants;
  D3D_FEATURE_LEVEL featureLevel{D3D_FEATURE_LEVEL_9_1};
  ComPtr<ID3D11Buffer> glassConstants;
  ComPtr<ID3D11InputLayout> inputLayout;
  ComPtr<ID3D11Buffer> vertexBuffer;
  ComPtr<ID3D11SamplerState> pointSampler;
  ComPtr<ID3D11SamplerState> linearSampler;
  ComPtr<ID3D11BlendState> opaqueBlend;
  ComPtr<ID3D11BlendState> premultipliedBlend;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11Texture2D> frameTexture;
  ComPtr<ID3D11ShaderResourceView> frameView;
  std::uint32_t frameWidth{0};
  std::uint32_t frameHeight{0};
  /** 曲面画面的预渲染纹理，按画面外接矩形的大小重建。 */
  ComPtr<ID3D11Texture2D> warpTexture;
  ComPtr<ID3D11ShaderResourceView> warpView;
  ComPtr<ID3D11RenderTargetView> warpTarget;
  UINT warpWidth{0};
  UINT warpHeight{0};
  ComPtr<ID3D11ShaderResourceView> overlayView;
  /** 1×1 的黑色纹理：没有画面时把屏幕区域涂黑。 */
  ComPtr<ID3D11ShaderResourceView> blackView;
  /**
   * 电视皮肤：配置与图片、图片纹理（上传过的图片记在 uploadedSkinImage，
   * 上传失败时纹理为空也不重试）、指示灯是否亮。
   */
  std::shared_ptr<const shared::SkinPackage> skin;
  ComPtr<ID3D11ShaderResourceView> skinView;
  std::shared_ptr<const shared::SkinImage> uploadedSkinImage;
  bool skinPowered{false};
  /** 各个提示框的矩形（设备像素，相对子窗口）：这些区域里的画面先模糊再叠上提示位图。 */
  std::vector<shared::ScreenRect> glass;
  /** 提示框的圆角半径（设备像素）。 */
  int glassRadius{0};
  bool frameVisible{false};
  shared::ScreenAspect aspect{shared::kDefaultScreenAspect};
  shared::ScreenScaling scaling{shared::kDefaultScreenScaling};
  shared::ScreenFilter filter{shared::kDefaultScreenFilter};
  shared::ScreenColor color{shared::kDefaultScreenColor};
  shared::TvEffect tvEffect{shared::kDefaultTvEffect};
  int cropLines{0};
  shared::ScreenRect rect;
  UINT swapWidth{0};
  UINT swapHeight{0};

  Impl() = default;
  ~Impl() {
    if (hwnd != nullptr) DestroyWindow(hwnd);
  }

  /** 窗口过程：对鼠标透明，鼠标与键盘都由主窗口处理；设置区域等露出子窗口内容时重画。 */
  static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
      case WM_NCHITTEST:
        return HTTRANSPARENT;
      case WM_ERASEBKGND:
        return 1;
      case WM_PAINT: {
        PAINTSTRUCT paint;
        BeginPaint(window, &paint);
        EndPaint(window, &paint);
        if (auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA))) self->render();
        return 0;
      }
      default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
  }

  void createDevice() {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3, D3D_FEATURE_LEVEL_9_2, D3D_FEATURE_LEVEL_9_1};
    DXGI_SWAP_CHAIN_DESC description{};
    description.BufferDesc.Width = std::max<UINT>(1, static_cast<UINT>(rect.width));
    description.BufferDesc.Height = std::max<UINT>(1, static_cast<UINT>(rect.height));
    description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.BufferCount = 1;
    description.OutputWindow = hwnd;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL achieved{};
    // 先用硬件设备；没有显卡或驱动（如虚拟机没有 3D 加速）时回退到 WARP 软件设备
    HRESULT result = E_FAIL;
    for (const D3D_DRIVER_TYPE driverType : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
      result = D3D11CreateDeviceAndSwapChain(nullptr, driverType, nullptr, 0, levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &description, &swapChain, &device, &achieved, &context);
      if (SUCCEEDED(result)) break;
    }
    if (FAILED(result)) throw std::runtime_error(tr("无法初始化画面渲染：创建不出 Direct3D 11 设备"));
    featureLevel = achieved;
    swapWidth = description.BufferDesc.Width;
    swapHeight = description.BufferDesc.Height;
    // 不让系统用 Alt+Enter 把画面切成独占全屏
    ComPtr<IDXGIFactory> factory;
    if (SUCCEEDED(swapChain->GetParent(IID_PPV_ARGS(&factory)))) factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_WINDOW_CHANGES);
    createResources();
    createRenderTarget();
  }

  void createResources() {
    check(device->CreateVertexShader(kScreenVertexShader, kScreenVertexShaderSize, nullptr, &vertexShader), tr("顶点着色器"));
    check(device->CreatePixelShader(kScreenPixelShader, kScreenPixelShaderSize, nullptr, &pixelShader), tr("像素着色器"));
    check(device->CreatePixelShader(kScreenGreenShader, kScreenGreenShaderSize, nullptr, &greenShader), tr("绿屏着色器"));
    check(device->CreatePixelShader(kScreenGrayShader, kScreenGrayShaderSize, nullptr, &grayShader), tr("黑白着色器"));
    check(device->CreatePixelShader(kScreenGlassShader, kScreenGlassShaderSize, nullptr, &glassShader), tr("毛玻璃着色器"));
    check(device->CreatePixelShader(kScreenScanlineShader, kScreenScanlineShaderSize, nullptr, &scanlineShader), tr("扫描线着色器"));
    D3D11_BUFFER_DESC scanlineDescription{};
    scanlineDescription.ByteWidth = sizeof(float) * 12;
    scanlineDescription.Usage = D3D11_USAGE_DYNAMIC;
    scanlineDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    scanlineDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(device->CreateBuffer(&scanlineDescription, nullptr, &scanlineConstants), tr("扫描线常量缓冲"));
    check(device->CreatePixelShader(kScreenSkinWarpShader, kScreenSkinWarpShaderSize, nullptr, &skinWarpShader), tr("画面曲率着色器"));
    check(device->CreatePixelShader(kScreenBezelShader, kScreenBezelShaderSize, nullptr, &bezelShader), tr("机壳受光着色器"));
    check(device->CreatePixelShader(kScreenDecorationShader, kScreenDecorationShaderSize, nullptr, &decorationShader), tr("皮肤装饰着色器"));
    check(device->CreatePixelShader(kScreenSkinLedShader, kScreenSkinLedShaderSize, nullptr, &skinLedShader), tr("电源指示灯着色器"));
    D3D11_BUFFER_DESC decorationDescription = scanlineDescription;
    decorationDescription.ByteWidth = sizeof(float) * 32;
    check(device->CreateBuffer(&decorationDescription, nullptr, &decorationConstants), tr("皮肤装饰常量缓冲"));
    // 显像管（曲面）的着色器模型是 4，功能级别 9_x 的设备创建不了，这时显像管效果退回到标准扫描线
    crtShader.Reset();
    crtConstants.Reset();
    if (featureLevel >= D3D_FEATURE_LEVEL_10_0) {
      check(device->CreatePixelShader(kScreenCrtShader, kScreenCrtShaderSize, nullptr, &crtShader), tr("显像管着色器"));
      D3D11_BUFFER_DESC crtDescription = scanlineDescription;
      crtDescription.ByteWidth = sizeof(float) * 16;
      check(device->CreateBuffer(&crtDescription, nullptr, &crtConstants), tr("显像管常量缓冲"));
    }
    D3D11_BUFFER_DESC constantDescription{};
    constantDescription.ByteWidth = sizeof(float) * 16;
    constantDescription.Usage = D3D11_USAGE_DYNAMIC;
    constantDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    constantDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(device->CreateBuffer(&constantDescription, nullptr, &glassConstants), tr("毛玻璃常量缓冲"));
    const D3D11_INPUT_ELEMENT_DESC elements[] = {{"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    check(device->CreateInputLayout(elements, static_cast<UINT>(std::size(elements)), kScreenVertexShader, kScreenVertexShaderSize, &inputLayout), tr("输入布局"));
    D3D11_BUFFER_DESC bufferDescription{};
    bufferDescription.ByteWidth = sizeof(Vertex) * 4;
    bufferDescription.Usage = D3D11_USAGE_DYNAMIC;
    bufferDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bufferDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(device->CreateBuffer(&bufferDescription, nullptr, &vertexBuffer), tr("顶点缓冲"));
    D3D11_SAMPLER_DESC samplerDescription{};
    samplerDescription.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    samplerDescription.AddressU = samplerDescription.AddressV = samplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
    samplerDescription.ComparisonFunc = D3D11_COMPARISON_NEVER;
    check(device->CreateSamplerState(&samplerDescription, &pointSampler), tr("最近邻采样器"));
    samplerDescription.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    check(device->CreateSamplerState(&samplerDescription, &linearSampler), tr("双线性采样器"));
    D3D11_BLEND_DESC blendDescription{};
    blendDescription.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    check(device->CreateBlendState(&blendDescription, &opaqueBlend), tr("不透明混合"));
    blendDescription.RenderTarget[0].BlendEnable = TRUE;
    blendDescription.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    blendDescription.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendDescription.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendDescription.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendDescription.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendDescription.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    check(device->CreateBlendState(&blendDescription, &premultipliedBlend), tr("预乘透明度混合"));
    D3D11_RASTERIZER_DESC rasterizerDescription{};
    rasterizerDescription.FillMode = D3D11_FILL_SOLID;
    rasterizerDescription.CullMode = D3D11_CULL_NONE;
    rasterizerDescription.DepthClipEnable = TRUE;
    check(device->CreateRasterizerState(&rasterizerDescription, &rasterizer), tr("光栅化状态"));
    createBlackTexture();
  }

  /** 创建 1×1 的黑色纹理。 */
  void createBlackTexture() {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = 1;
    description.Height = 1;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const std::uint32_t black = 0xFF000000u;
    const D3D11_SUBRESOURCE_DATA data{&black, sizeof(black), 0};
    ComPtr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&description, &data, &texture), tr("黑色纹理"));
    check(device->CreateShaderResourceView(texture.Get(), nullptr, &blackView), tr("黑色纹理视图"));
  }

  static void check(HRESULT result, const char* what) {
    if (FAILED(result)) throw std::runtime_error(trf("无法初始化画面渲染：创建{what}失败", {{"what", what}}));
  }

  /** 单色模式的取值，着色器按它选择：0 彩色、1 绿屏、2 黑白。 */
  float monoMode() const { return color == shared::ScreenColor::Green ? 1.0f : (color == shared::ScreenColor::Gray ? 2.0f : 0.0f); }

  /** 不带电视效果时画面用的着色器。 */
  ID3D11PixelShader* plainShader() const { return color == shared::ScreenColor::Green ? greenShader.Get() : (color == shared::ScreenColor::Gray ? grayShader.Get() : pixelShader.Get()); }

  void createRenderTarget() {
    ComPtr<ID3D11Texture2D> backBuffer;
    check(swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer)), tr("后台缓冲"));
    check(device->CreateRenderTargetView(backBuffer.Get(), nullptr, &renderTarget), tr("渲染目标"));
  }

  /** 曲面画面的预渲染目标按外接矩形重建；失败时本次仍按普通画面显示。 */
  bool ensureWarpTarget(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    const UINT targetWidth = static_cast<UINT>(width);
    const UINT targetHeight = static_cast<UINT>(height);
    if (warpTexture && targetWidth == warpWidth && targetHeight == warpHeight) return true;
    warpTexture.Reset();
    warpView.Reset();
    warpTarget.Reset();
    D3D11_TEXTURE2D_DESC description{};
    description.Width = targetWidth;
    description.Height = targetHeight;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &warpTexture))) return false;
    if (FAILED(device->CreateRenderTargetView(warpTexture.Get(), nullptr, &warpTarget))) return false;
    if (FAILED(device->CreateShaderResourceView(warpTexture.Get(), nullptr, &warpView))) return false;
    warpWidth = targetWidth;
    warpHeight = targetHeight;
    return true;
  }

  /** 让交换链的缓冲与子窗口一样大。 */
  void resizeSwapChain() {
    const UINT width = std::max<UINT>(1, static_cast<UINT>(rect.width));
    const UINT height = std::max<UINT>(1, static_cast<UINT>(rect.height));
    if (width == swapWidth && height == swapHeight) return;
    context->OMSetRenderTargets(0, nullptr, nullptr);
    renderTarget.Reset();
    if (FAILED(swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0))) return;
    swapWidth = width;
    swapHeight = height;
    createRenderTarget();
  }

  /** 设备丢失后重新创建设备与全部资源；帧纹理由下一帧补上。 */
  void recoverDevice() {
    context.Reset();
    renderTarget.Reset();
    swapChain.Reset();
    device.Reset();
    frameTexture.Reset();
    frameView.Reset();
    warpTexture.Reset();
    warpView.Reset();
    warpTarget.Reset();
    warpWidth = warpHeight = 0;
    overlayView.Reset();
    blackView.Reset();
    skinView.Reset();
    uploadedSkinImage.reset();
    frameWidth = frameHeight = 0;
    createDevice();
  }

  void writeQuad(float left, float top, float right, float bottom, float u0, float u1, float v0, float v1) {
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(vertexBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    auto* vertices = static_cast<Vertex*>(mapped.pData);
    // 三角形带：左上、右上、左下、右下
    vertices[0] = Vertex{left, top, u0, v0};
    vertices[1] = Vertex{right, top, u1, v0};
    vertices[2] = Vertex{left, bottom, u0, v1};
    vertices[3] = Vertex{right, bottom, u1, v1};
    context->Unmap(vertexBuffer.Get(), 0);
  }

  /** 把纹理的 [u0, u1] x [v0, v1] 这一块画满 viewport。 */
  void draw(ID3D11ShaderResourceView* view, ID3D11SamplerState* sampler, ID3D11BlendState* blend, const shared::ScreenRect& viewport, float u0, float u1, float v0, float v1) {
    writeQuad(-1.0f, 1.0f, 1.0f, -1.0f, u0, u1, v0, v1);
    const D3D11_VIEWPORT area{static_cast<float>(viewport.x), static_cast<float>(viewport.y), static_cast<float>(viewport.width), static_cast<float>(viewport.height), 0.0f, 1.0f};
    context->RSSetViewports(1, &area);
    context->OMSetBlendState(blend, nullptr, 0xffffffff);
    context->PSSetShaderResources(0, 1, &view);
    ID3D11SamplerState* samplers[] = {sampler};
    context->PSSetSamplers(0, 1, samplers);
    context->Draw(4, 0);
  }

  /**
   * 毛玻璃：把一个提示框与画面相交的区域里的画面换成模糊后的，再由提示位图叠上底色与文字；画面之外是黑底，不需要模糊。
   * video 是画面在子窗口里的矩形，v0、v1 是它对应的纹理纵坐标范围。
   */
  void drawGlass(const shared::ScreenRect& box, const shared::ScreenRect& video, float v0, float v1, ID3D11ShaderResourceView* sourceView) {
    if (box.width <= 0 || box.height <= 0 || video.width <= 0 || video.height <= 0) return;
    const int left = std::max(box.x, video.x);
    const int top = std::max(box.y, video.y);
    const int right = std::min(box.x + box.width, video.x + video.width);
    const int bottom = std::min(box.y + box.height, video.y + video.height);
    if (right <= left || bottom <= top) return;
    const float width = static_cast<float>(video.width);
    const float height = static_cast<float>(video.height);
    const float u0 = static_cast<float>(left - video.x) / width;
    const float u1 = static_cast<float>(right - video.x) / width;
    const float t0 = v0 + static_cast<float>(top - video.y) / height * (v1 - v0);
    const float t1 = v0 + static_cast<float>(bottom - video.y) / height * (v1 - v0);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(glassConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    auto* params = static_cast<float*>(mapped.pData);
    // 纹理坐标换算成像素位置的系数见 screen.hlsl
    const float scaleY = height / (v1 - v0);
    const float radius = std::min(static_cast<float>(glassRadius), std::min(static_cast<float>(box.width), static_cast<float>(box.height)) / 2.0f);
    params[0] = kGlassBlurRadius / width;
    params[1] = kGlassBlurRadius / height * (v1 - v0);
    params[2] = static_cast<float>(video.x);
    params[3] = static_cast<float>(video.y) - v0 * scaleY;
    params[4] = width;
    params[5] = scaleY;
    params[6] = static_cast<float>(box.x) + static_cast<float>(box.width) / 2.0f;
    params[7] = static_cast<float>(box.y) + static_cast<float>(box.height) / 2.0f;
    params[8] = static_cast<float>(box.width) / 2.0f - radius;
    params[9] = static_cast<float>(box.height) / 2.0f - radius;
    params[10] = radius;
    params[11] = 0.0f;
    // 绿屏、黑白时模糊后的画面也要是同样的单色，否则提示框下会透出彩色
    // 着色器里模糊的结果还没除以总权重 28，所以这四个常量都除以 28
    const float mono = monoMode();
    params[12] = (mono > 0.0f ? 0.0f : 1.0f) / 28.0f;
    params[13] = (mono > 1.0f ? 1.0f : (mono > 0.0f ? 0.2f : 0.0f)) / 28.0f;
    params[14] = (mono > 0.0f ? 1.0f : 0.0f) / 28.0f;
    params[15] = (mono > 1.0f ? 1.0f : (mono > 0.0f ? 0.25f : 0.0f)) / 28.0f;
    context->Unmap(glassConstants.Get(), 0);
    ID3D11Buffer* constants[] = {glassConstants.Get()};
    context->PSSetConstantBuffers(0, 1, constants);
    context->PSSetShader(glassShader.Get(), nullptr, 0);
    draw(sourceView, linearSampler.Get(), opaqueBlend.Get(), shared::ScreenRect{left, top, right - left, bottom - top}, u0, u1, t0, t1);
    context->PSSetShader(pixelShader.Get(), nullptr, 0);
  }

  /**
   * 扫描线：把扫描线着色器的参数写进常量缓冲并绑定；写不进去时返回假，调用方用普通着色器。
   * linePixels 是每条源扫描线占的设备像素数：不到 3 个时效果按比例减弱，不到 1 个时没有效果。
   */
  bool bindScanlines(const shared::ScreenRect& video, float linePixels) {
    const ScanlineProfile& profile = profileOf(tvEffect);
    const float strength = std::clamp((linePixels - 1.0f) / 2.0f, 0.0f, 1.0f);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(scanlineConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    auto* params = static_cast<float*>(mapped.pData);
    params[0] = static_cast<float>(frameWidth);
    params[1] = static_cast<float>(frameHeight);
    params[2] = profile.depth;
    params[3] = profile.power;
    params[4] = profile.blur;
    params[5] = 1.0f + (profile.gain - 1.0f) * strength;
    params[6] = monoMode();
    params[7] = strength;
    params[8] = static_cast<float>(video.width);
    params[9] = profile.mask;
    params[10] = profile.bloom;
    params[11] = 0.0f;
    context->Unmap(scanlineConstants.Get(), 0);
    ID3D11Buffer* constants[] = {scanlineConstants.Get()};
    context->PSSetConstantBuffers(0, 1, constants);
    return true;
  }

  /**
   * 显像管（曲面或平面）：把显像管着色器的参数写进常量缓冲并绑定；
   * 设备不支持（没有这个着色器）或写不进去时返回假。
   * top、bottom 是画面在纹理里的纵向范围（裁掉上下各几行后）。
   */
  bool bindCrt(const shared::ScreenRect& video, int visibleHeight, float top, float bottom) {
    if (!crtShader || !crtConstants) return false;
    const double aspectY = static_cast<double>(video.height) / static_cast<double>(video.width);
    // 整幅画面都要看得见，不裁掉上下边缘的扫描线；左右与上下多出来的一小条是黑的
    const shared::CrtStretch stretch = shared::crtStretchFor(1.0, aspectY, true);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(crtConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    auto* params = static_cast<float*>(mapped.pData);
    params[0] = static_cast<float>(frameWidth);
    params[1] = static_cast<float>(frameHeight);
    params[2] = static_cast<float>(visibleHeight) / static_cast<float>(video.height);
    params[3] = static_cast<float>(video.width);
    params[4] = top;
    params[5] = bottom - top;
    // 行数超过 200 的画面（如学习机的 480 行）两行算一条扫描线
    params[6] = static_cast<float>(std::clamp(visibleHeight / 200, 1, 2));
    params[7] = tvEffect == shared::TvEffect::Crt ? 1.0f : 0.0f;
    params[8] = 1.0f;
    params[9] = static_cast<float>(aspectY);
    params[10] = static_cast<float>(stretch.x);
    params[11] = static_cast<float>(stretch.y);
    params[12] = static_cast<float>(stretch.scale);
    params[13] = monoMode();
    params[14] = 0.0f;
    params[15] = 0.0f;
    context->Unmap(crtConstants.Get(), 0);
    ID3D11Buffer* constants[] = {crtConstants.Get()};
    context->PSSetConstantBuffers(0, 1, constants);
    return true;
  }

  /** 设备功能级别允许的最大纹理边长。 */
  int maxTextureExtent() const {
    if (featureLevel >= D3D_FEATURE_LEVEL_11_0) return 16384;
    if (featureLevel >= D3D_FEATURE_LEVEL_10_0) return 8192;
    return featureLevel >= D3D_FEATURE_LEVEL_9_3 ? 4096 : 2048;
  }

  /**
   * 把皮肤图上传成纹理：超过设备上限的缩小；
   * 功能级别 10_0 及以上带多级缩小图，让皮肤缩小显示时平滑，
   * 9_x 的设备不支持非 2 的幂尺寸的多级纹理，只用原图。
   */
  void uploadSkin() {
    skinView.Reset();
    uploadedSkinImage = skin ? skin->image : nullptr;
    if (!uploadedSkinImage || !uploadedSkinImage->valid() || !device) return;
    const shared::SkinImage limited = shared::limitSkinImage(*uploadedSkinImage, maxTextureExtent());
    std::vector<shared::SkinImage> chain = shared::buildSkinMipChain(limited);
    if (featureLevel < D3D_FEATURE_LEVEL_10_0 && chain.size() > 1) chain.resize(1);
    std::vector<D3D11_SUBRESOURCE_DATA> data(chain.size());
    for (std::size_t level = 0; level < chain.size(); ++level) data[level] = D3D11_SUBRESOURCE_DATA{chain[level].pixels.data(), static_cast<UINT>(chain[level].width) * 4, 0};
    D3D11_TEXTURE2D_DESC description{};
    description.Width = static_cast<UINT>(chain[0].width);
    description.Height = static_cast<UINT>(chain[0].height);
    description.MipLevels = static_cast<UINT>(chain.size());
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(device->CreateTexture2D(&description, data.data(), &texture))) device->CreateShaderResourceView(texture.Get(), nullptr, &skinView);
  }

  /**
   * 装饰层：把弧形屏幕、机壳受光与指示灯的参数写进常量缓冲并绑定（参数含义见 screen.hlsl）；
   * 写不进去时返回假。
   */
  bool bindDecoration(const shared::ScreenRect& video, float frameTop, float frameBottom) {
    const shared::SkinConfig& config = skin->config;
    const shared::ScreenRect screen = shared::skinScreenPixels(config, rect.width, rect.height);
    const shared::SkinPixelRect led = shared::skinLedPixels(config.led, rect.width, rect.height);
    const float halfWidth = std::max(0.5f, static_cast<float>(led.width / 2.0));
    const float halfHeight = std::max(0.5f, static_cast<float>(led.height / 2.0));
    const float shortHalf = std::min(halfWidth, halfHeight);
    const shared::SkinRgb tint = skinPowered ? shared::skinLedOnColor(config.led.color) : shared::skinLedOffColor(config.led.color);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(decorationConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    auto* params = static_cast<float*>(mapped.pData);
    params[0] = static_cast<float>(rect.width);
    params[1] = static_cast<float>(rect.height);
    params[2] = static_cast<float>(screen.x);
    params[3] = static_cast<float>(screen.y);
    params[4] = static_cast<float>(screen.width);
    params[5] = static_cast<float>(screen.height);
    params[6] = static_cast<float>(shared::skinScreenRadiusPixels(config, rect.width, rect.height));
    params[7] = static_cast<float>(config.screenBendX * screen.width);
    params[8] = static_cast<float>(config.screenBendY * screen.height);
    params[9] = static_cast<float>(shared::skinGlassInsetPixels(config, rect.width, rect.height));
    params[10] = static_cast<float>(config.bezelLightStrength);
    params[11] = static_cast<float>(config.bezelLightSpread * std::min(screen.width, screen.height));
    params[12] = static_cast<float>(video.x);
    params[13] = static_cast<float>(video.y);
    params[14] = static_cast<float>(std::max(video.width, 1));
    params[15] = static_cast<float>(std::max(video.height, 1));
    params[16] = frameTop;
    params[17] = frameBottom;
    params[18] = monoMode();
    params[19] = 0.0f;
    params[20] = static_cast<float>(led.x + led.width / 2.0);
    params[21] = static_cast<float>(led.y + led.height / 2.0);
    params[22] = halfWidth;
    params[23] = halfHeight;
    params[24] = config.led.shape == shared::SkinLedShape::Circle ? shortHalf : static_cast<float>(shortHalf * kSquareLedRounding);
    params[25] = !config.led.enabled ? 0.0f : (skinPowered ? 1.0f : kLedOffOpacity);
    params[26] = kGlowFalloffPerDiameter / (shortHalf * 2.0f);
    params[27] = 0.0f;
    params[28] = tint.r;
    params[29] = tint.g;
    params[30] = tint.b;
    params[31] = config.led.enabled && skinPowered ? kLedGlowAmount : 0.0f;
    context->Unmap(decorationConstants.Get(), 0);
    ID3D11Buffer* constants[] = {decorationConstants.Get()};
    context->PSSetConstantBuffers(0, 1, constants);
    return true;
  }

  /** 皮肤的机壳受光、弧形玻璃与指示灯，用预乘混合叠在画面之上。 */
  void drawSkinDecoration(const shared::ScreenRect& video, float frameTop, float frameBottom, bool frameReady, ID3D11ShaderResourceView* sourceView) {
    const shared::SkinConfig& config = skin->config;
    const bool curved = config.screenRadius > 0.0 || config.screenBendX != 0.0 || config.screenBendY != 0.0;
    const bool illuminated = frameReady && config.bezelLightStrength > 0.0;
    if (!skinView || (!curved && !illuminated && !config.led.enabled) || !bindDecoration(video, frameTop, frameBottom)) return;
    ID3D11ShaderResourceView* videoView = frameReady && sourceView ? sourceView : blackView.Get();
    context->PSSetShaderResources(1, 1, &videoView);
    if (curved && decorationShader) {
      context->PSSetShader(decorationShader.Get(), nullptr, 0);
      draw(skinView.Get(), linearSampler.Get(), premultipliedBlend.Get(), shared::ScreenRect{0, 0, rect.width, rect.height}, 0.0f, 1.0f, 0.0f, 1.0f);
    }
    // 受光在恢复皮肤与玻璃边之后叠加，指示灯最后盖住光照
    if (illuminated && bezelShader) {
      context->PSSetShader(bezelShader.Get(), nullptr, 0);
      draw(skinView.Get(), linearSampler.Get(), premultipliedBlend.Get(), shared::ScreenRect{0, 0, rect.width, rect.height}, 0.0f, 1.0f, 0.0f, 1.0f);
    }
    if (config.led.enabled && skinLedShader) {
      context->PSSetShader(skinLedShader.Get(), nullptr, 0);
      draw(skinView.Get(), linearSampler.Get(), premultipliedBlend.Get(), shared::ScreenRect{0, 0, rect.width, rect.height}, 0.0f, 1.0f, 0.0f, 1.0f);
    }
    context->PSSetShader(pixelShader.Get(), nullptr, 0);
  }

  /** 把原始帧按屏幕曲率画进临时纹理，再把后台缓冲还原为后续绘制目标。 */
  bool renderSkinWarp(const shared::ScreenRect& video, float frameTop, float frameBottom) {
    const shared::SkinConfig& config = skin->config;
    if (!skinWarpShader || (config.screenBendX == 0.0 && config.screenBendY == 0.0)) return false;
    // 重建或改用渲染目标前，先解绑上一帧作为输入的同一纹理
    ID3D11ShaderResourceView* emptyView = nullptr;
    context->PSSetShaderResources(1, 1, &emptyView);
    if (!ensureWarpTarget(video.width, video.height) || !bindDecoration(video, frameTop, frameBottom)) return false;
    ID3D11RenderTargetView* targets[] = {warpTarget.Get()};
    context->OMSetRenderTargets(1, targets, nullptr);
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTargetView(warpTarget.Get(), black);
    context->PSSetShader(skinWarpShader.Get(), nullptr, 0);
    draw(frameView.Get(), linearSampler.Get(), opaqueBlend.Get(), shared::ScreenRect{0, 0, video.width, video.height}, 0.0f, 1.0f, 0.0f, 1.0f);
    ID3D11RenderTargetView* backBuffer[] = {renderTarget.Get()};
    context->OMSetRenderTargets(1, backBuffer, nullptr);
    context->PSSetShader(pixelShader.Get(), nullptr, 0);
    return true;
  }

  void render() {
    if (rect.width <= 0 || rect.height <= 0) return;
    if (!device) recoverDevice();
    resizeSwapChain();
    if (!renderTarget) return;
    ID3D11RenderTargetView* targets[] = {renderTarget.Get()};
    context->OMSetRenderTargets(1, targets, nullptr);
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTargetView(renderTarget.Get(), black);
    context->IASetInputLayout(inputLayout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    const UINT stride = sizeof(Vertex);
    const UINT offset = 0;
    ID3D11Buffer* buffers[] = {vertexBuffer.Get()};
    context->IASetVertexBuffers(0, 1, buffers, &stride, &offset);
    context->VSSetShader(vertexShader.Get(), nullptr, 0);
    context->PSSetShader(pixelShader.Get(), nullptr, 0);
    context->RSSetState(rasterizer.Get());
    if (skin && uploadedSkinImage != skin->image) uploadSkin();
    // 有皮肤时先铺满皮肤图，画面放进它的屏幕区域；没有皮肤时画面按比例与缩放方式居中
    const bool frameReady = frameVisible && frameView && frameWidth > 0 && frameHeight > 0 && static_cast<int>(frameHeight) > cropLines * 2;
    const int visibleHeight = static_cast<int>(frameHeight) - cropLines * 2;
    float frameTop = 0.0f;
    float frameBottom = 1.0f;
    shared::ScreenRect video;
    const bool skinActive = skin && skinView;
    if (skinActive) {
      draw(skinView.Get(), linearSampler.Get(), opaqueBlend.Get(), shared::ScreenRect{0, 0, rect.width, rect.height}, 0.0f, 1.0f, 0.0f, 1.0f);
      // 屏幕区域是显像管玻璃，先铺黑，游戏画面在里面留出一圈边
      const shared::ScreenRect tube = shared::skinScreenPixels(skin->config, rect.width, rect.height);
      if (tube.width > 0 && tube.height > 0) draw(blackView.Get(), pointSampler.Get(), opaqueBlend.Get(), tube, 0.0f, 1.0f, 0.0f, 1.0f);
      video = shared::skinPicturePixels(skin->config, rect.width, rect.height);
    } else if (frameReady) {
      // 画面框四周留一圈玻璃边，画面在里面按比例与缩放方式摆放，不顶着框的边
      const shared::ScreenRect canvas = shared::glassCanvas(rect.width, rect.height);
      video = shared::computeScreenRect(canvas.width, canvas.height, frameWidth, visibleHeight, aspect, scaling);
      video.x += canvas.x;
      video.y += canvas.y;
    }
    float sourceTop = 0.0f;
    float sourceBottom = 1.0f;
    ID3D11ShaderResourceView* sourceView = frameView.Get();
    if (video.width > 0 && video.height > 0 && !frameReady) {
      draw(blackView.Get(), pointSampler.Get(), opaqueBlend.Get(), video, 0.0f, 1.0f, 0.0f, 1.0f);
    } else if (video.width > 0 && video.height > 0) {
      frameTop = static_cast<float>(cropLines) / static_cast<float>(frameHeight);
      frameBottom = static_cast<float>(static_cast<int>(frameHeight) - cropLines) / static_cast<float>(frameHeight);
      sourceTop = frameTop;
      sourceBottom = frameBottom;
      if (skinActive && renderSkinWarp(video, frameTop, frameBottom)) {
        sourceView = warpView.Get();
        sourceTop = 0.0f;
        sourceBottom = 1.0f;
      }
      const bool pixelated = (!skinActive && scaling == shared::ScreenScaling::Integer) || filter == shared::ScreenFilter::Pixel;
      // 显像管用自己的着色器（设备不支持时退回标准扫描线）；
      // 横向晕开的扫描线需要双线性采样，其余的仍按原来的采样方式
      const bool crtWanted = tvEffect == shared::TvEffect::Crt || tvEffect == shared::TvEffect::CrtFlat;
      const bool crt = crtWanted && bindCrt(video, visibleHeight, sourceTop, sourceBottom);
      const bool scanlines = !crt && tvEffect != shared::TvEffect::Off && bindScanlines(video, static_cast<float>(video.height) / static_cast<float>(visibleHeight));
      const bool smoothSampling = !crt && (!pixelated || (scanlines && profileOf(tvEffect).blur > 0.0f));
      ID3D11PixelShader* shader = crt ? crtShader.Get() : (scanlines ? scanlineShader.Get() : plainShader());
      context->PSSetShader(shader, nullptr, 0);
      draw(sourceView, smoothSampling ? linearSampler.Get() : pointSampler.Get(), opaqueBlend.Get(), video, 0.0f, 1.0f, sourceTop, sourceBottom);
      // 提示位图不能被绿屏着色器处理
      context->PSSetShader(pixelShader.Get(), nullptr, 0);
      if (overlayView) {
        for (const auto& box : glass) drawGlass(box, video, sourceTop, sourceBottom, sourceView);
      }
    }
    if (skinActive) drawSkinDecoration(video, sourceTop, sourceBottom, frameReady, sourceView);
    if (overlayView) draw(overlayView.Get(), linearSampler.Get(), premultipliedBlend.Get(), shared::ScreenRect{0, 0, rect.width, rect.height}, 0.0f, 1.0f, 0.0f, 1.0f);
    // 不等垂直同步：界面线程不能被显示器的刷新卡住，窗口合成由系统负责，不会撕裂
    const HRESULT presented = swapChain->Present(0, 0);
    if (presented == DXGI_ERROR_DEVICE_REMOVED || presented == DXGI_ERROR_DEVICE_RESET) {
      device.Reset();
      context.Reset();
      swapChain.Reset();
      renderTarget.Reset();
    }
  }
};

ScreenWindow::ScreenWindow(void* parentWindow) : impl_(std::make_unique<Impl>()) {
  static const ATOM registered = [] {
    WNDCLASSEXW windowClass{sizeof(windowClass)};
    windowClass.lpfnWndProc = &Impl::procedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // 32512 即 IDC_ARROW
    windowClass.lpszClassName = kWindowClass;
    return RegisterClassExW(&windowClass);
  }();
  if (registered == 0) throw std::runtime_error(tr("注册画面窗口类失败"));
  impl_->parent = static_cast<HWND>(parentWindow);
  impl_->hwnd = CreateWindowExW(0, kWindowClass, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1, impl_->parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (impl_->hwnd == nullptr) throw std::runtime_error(tr("创建画面窗口失败"));
  SetWindowLongPtrW(impl_->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(impl_.get()));
  impl_->createDevice();
}

ScreenWindow::~ScreenWindow() {
  if (impl_ != nullptr && impl_->hwnd != nullptr) SetWindowLongPtrW(impl_->hwnd, GWLP_USERDATA, 0);
}

void* ScreenWindow::handle() const { return impl_->hwnd; }

void ScreenWindow::setBounds(const shared::ScreenRect& rect) {
  if (rect == impl_->rect) return;
  impl_->rect = rect;
  if (rect.width <= 0 || rect.height <= 0) {
    ShowWindow(impl_->hwnd, SW_HIDE);
    return;
  }
  SetWindowPos(impl_->hwnd, HWND_TOP, rect.x, rect.y, rect.width, rect.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  impl_->render();
}

shared::ScreenRect ScreenWindow::bounds() const { return impl_->rect; }

shared::ScreenRect ScreenWindow::screenBounds() const {
  RECT area{};
  if (impl_->rect.width <= 0 || impl_->rect.height <= 0 || GetWindowRect(impl_->hwnd, &area) == FALSE) return shared::ScreenRect{};
  return shared::ScreenRect{area.left, area.top, area.right - area.left, area.bottom - area.top};
}

void ScreenWindow::setView(shared::ScreenAspect aspect, shared::ScreenScaling scaling, shared::ScreenFilter filter, shared::ScreenColor color, int cropLines) {
  if (impl_->aspect == aspect && impl_->scaling == scaling && impl_->filter == filter && impl_->color == color && impl_->cropLines == cropLines) return;
  impl_->aspect = aspect;
  impl_->scaling = scaling;
  impl_->filter = filter;
  impl_->color = color;
  impl_->cropLines = cropLines;
  impl_->render();
}

void ScreenWindow::setTvEffect(shared::TvEffect effect) {
  if (impl_->tvEffect == effect) return;
  impl_->tvEffect = effect;
  impl_->render();
}

void ScreenWindow::setSkin(const std::shared_ptr<const shared::SkinPackage>& skin) {
  impl_->skin = skin;
  if (!skin) {
    impl_->skinView.Reset();
    impl_->uploadedSkinImage.reset();
  }
  impl_->render();
}

void ScreenWindow::setSkinPowered(bool powered) {
  if (impl_->skinPowered == powered) return;
  impl_->skinPowered = powered;
  if (impl_->skin) impl_->render();
}


void ScreenWindow::setFrame(const std::uint32_t* pixels, std::uint32_t width, std::uint32_t height) {
  Impl& self = *impl_;
  if (width == 0 || height == 0 || pixels == nullptr) return;
  if (!self.device) {
    if (self.rect.width <= 0) return;
    self.recoverDevice();
  }
  if (!self.frameTexture || self.frameWidth != width || self.frameHeight != height) {
    self.frameTexture.Reset();
    self.frameView.Reset();
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width;
    description.Height = height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DYNAMIC;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(self.device->CreateTexture2D(&description, nullptr, &self.frameTexture))) return;
    if (FAILED(self.device->CreateShaderResourceView(self.frameTexture.Get(), nullptr, &self.frameView))) {
      self.frameTexture.Reset();
      return;
    }
    self.frameWidth = width;
    self.frameHeight = height;
  }
  D3D11_MAPPED_SUBRESOURCE mapped{};
  if (FAILED(self.context->Map(self.frameTexture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
  const std::size_t rowBytes = static_cast<std::size_t>(width) * sizeof(std::uint32_t);
  auto* destination = static_cast<std::uint8_t*>(mapped.pData);
  for (std::uint32_t row = 0; row < height; ++row) std::memcpy(destination + static_cast<std::size_t>(row) * mapped.RowPitch, pixels + static_cast<std::size_t>(row) * width, rowBytes);
  self.context->Unmap(self.frameTexture.Get(), 0);
}

void ScreenWindow::setFrameVisible(bool visible) {
  if (impl_->frameVisible == visible) return;
  impl_->frameVisible = visible;
  impl_->render();
}

void ScreenWindow::setOverlay(const std::uint8_t* pixels, int width, int height, const std::vector<shared::ScreenRect>& glass, int glassRadius) {
  Impl& self = *impl_;
  self.overlayView.Reset();
  self.glass = pixels != nullptr ? glass : std::vector<shared::ScreenRect>{};
  self.glassRadius = glassRadius;
  if (pixels != nullptr && width > 0 && height > 0 && self.device) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = static_cast<UINT>(width);
    description.Height = static_cast<UINT>(height);
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data{pixels, static_cast<UINT>(width) * 4, 0};
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(self.device->CreateTexture2D(&description, &data, &texture))) self.device->CreateShaderResourceView(texture.Get(), nullptr, &self.overlayView);
  }
  self.render();
}

void ScreenWindow::render() { impl_->render(); }

}  // namespace ember::win32::platform
