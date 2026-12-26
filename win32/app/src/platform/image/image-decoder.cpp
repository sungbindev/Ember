/*
 * ------------------------------------------------------------------------
 * 名称：image-decoder.cpp
 * 说明：图片解码的实现（Windows 图像组件）。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-13
 * 备注：流程是从内存建流，解码第一帧，按 EXIF 拍摄方向转正，过大时缩小，
 *       转成预乘透明度的 BGRA（铺在黑色上就是它本身），最后调成 RGBA 顺序。
 * ------------------------------------------------------------------------
 */

#include "platform/image/image-decoder.hpp"

#include <windows.h>

#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "shared/i18n/i18n.hpp"

namespace ember::win32::platform {

using ::ember::i18n::tr;

namespace {

using Microsoft::WRL::ComPtr;

/** 相机写在 JPEG 里的拍摄方向（EXIF 的 Orientation）在元数据里的路径。 */
constexpr wchar_t kOrientationQuery[] = L"/app1/ifd/{ushort=274}";

/** COM 的初始化范围：线程已经用别的模式初始化过也能用。 */
class ComScope {
 public:
  ComScope() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
  ~ComScope() {
    if (SUCCEEDED(result_)) CoUninitialize();
  }
  ComScope(const ComScope&) = delete;
  ComScope& operator=(const ComScope&) = delete;

  [[nodiscard]] bool usable() const { return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE; }

 private:
  HRESULT result_;
};

/** EXIF 拍摄方向（1 到 8）对应的转正变换。 */
WICBitmapTransformOptions transformFor(unsigned orientation) {
  switch (orientation) {
    case 2: return WICBitmapTransformFlipHorizontal;
    case 3: return WICBitmapTransformRotate180;
    case 4: return WICBitmapTransformFlipVertical;
    case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
    case 6: return WICBitmapTransformRotate90;
    case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
    case 8: return WICBitmapTransformRotate270;
    default: return WICBitmapTransformRotate0;
  }
}

/** 读出帧里记录的拍摄方向；没有记录（不是 JPEG、没有 EXIF）时是 1。 */
unsigned readOrientation(IWICBitmapFrameDecode* frame) {
  ComPtr<IWICMetadataQueryReader> reader;
  if (FAILED(frame->GetMetadataQueryReader(&reader))) return 1;
  PROPVARIANT value;
  PropVariantInit(&value);
  unsigned orientation = 1;
  if (SUCCEEDED(reader->GetMetadataByName(kOrientationQuery, &value)) && value.vt == VT_UI2) orientation = value.uiVal;
  PropVariantClear(&value);
  return orientation;
}

bool fail(std::string& error) {
  error = tr("无法读取这张图片。请换一张（支持 PNG、JPG、BMP、GIF、TIFF 格式）");
  return false;
}

}  // namespace

bool decodeImage(const std::uint8_t* data, std::size_t size, int maxExtent, shared::SkinImage& image, std::string& error) {
  if (data == nullptr || size == 0 || size > 0xFFFFFFFFull || maxExtent <= 0) return fail(error);
  const ComScope com;
  if (!com.usable()) return fail(error);
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return fail(error);
  ComPtr<IWICStream> stream;
  if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(size)))) return fail(error);
  ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) return fail(error);
  ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(decoder->GetFrame(0, &frame))) return fail(error);

  // 先按拍摄方向转正
  ComPtr<IWICBitmapSource> source = frame;
  const WICBitmapTransformOptions transform = transformFor(readOrientation(frame.Get()));
  if (transform != WICBitmapTransformRotate0) {
    ComPtr<IWICBitmapFlipRotator> rotator;
    if (FAILED(factory->CreateBitmapFlipRotator(&rotator)) || FAILED(rotator->Initialize(source.Get(), transform))) return fail(error);
    source = rotator;
  }
  UINT width = 0;
  UINT height = 0;
  if (FAILED(source->GetSize(&width, &height)) || width == 0 || height == 0) return fail(error);

  // 过大的图片在这里缩小：边长不超过 maxExtent，保持比例
  const double longest = static_cast<double>(std::max(width, height));
  if (longest > static_cast<double>(maxExtent)) {
    const double factor = static_cast<double>(maxExtent) / longest;
    const UINT scaledWidth = std::max<UINT>(1, static_cast<UINT>(std::lround(width * factor)));
    const UINT scaledHeight = std::max<UINT>(1, static_cast<UINT>(std::lround(height * factor)));
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(source.Get(), scaledWidth, scaledHeight, WICBitmapInterpolationModeFant))) return fail(error);
    source = scaler;
    width = scaledWidth;
    height = scaledHeight;
  }

  // 预乘透明度的 BGRA：颜色已经乘过透明度，等于把图片铺在黑色上
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return fail(error);
  shared::SkinImage decoded;
  decoded.width = static_cast<int>(width);
  decoded.height = static_cast<int>(height);
  decoded.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  if (FAILED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(decoded.pixels.size() * 4), reinterpret_cast<BYTE*>(decoded.pixels.data())))) return fail(error);
  // BGRA 调成 RGBA 顺序，不透明
  for (std::uint32_t& pixel : decoded.pixels) {
    const std::uint32_t blue = pixel & 0xFFu;
    const std::uint32_t green = (pixel >> 8) & 0xFFu;
    const std::uint32_t red = (pixel >> 16) & 0xFFu;
    pixel = red | (green << 8) | (blue << 16) | (0xFFu << 24);
  }
  image = std::move(decoded);
  return true;
}

}  // namespace ember::win32::platform
