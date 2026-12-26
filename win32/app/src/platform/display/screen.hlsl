// ------------------------------------------------------------------------
// 名称：screen.hlsl
// 说明：运行画面的着色器：顶点着色器把已经算好的位置与纹理坐标原样交给光栅化，像素着色器按采样器取纹理的颜色；绿屏与黑白的像素着色器把颜色换成绿色荧光屏与黑白电视的明暗；扫描线的像素着色器模拟电视机的扫描线；毛玻璃的像素着色器对画面纹理做模糊；电视皮肤的着色器画机壳受光、弧形屏幕与电源指示灯。
// 作者：sungbin
// 邮箱：sungbin@3578.cn
// 日期：2026-12-20
// 备注：用 level_9_1 的档次编译，在 Direct3D 11 的全部功能级别（9_1 到 11_0）上都能运行；
//       干净的 Windows 7 没有 d3dcompiler_47.dll，所以不在运行时编译：由 ember/tools/build/gen-screen-shaders.mjs 用 fxc 编译成字节码，
//       写进 screen-shaders.generated.cpp（提交进仓库）。改了这个文件要重新运行那个脚本。
// ------------------------------------------------------------------------

struct VertexInput {
  float2 position : POSITION;
  float2 uv : TEXCOORD0;
};

struct PixelInput {
  float4 position : SV_Position;
  float2 uv : TEXCOORD0;
};

Texture2D screenTexture : register(t0);
SamplerState screenSampler : register(s0);

PixelInput vertexMain(VertexInput input) {
  PixelInput output;
  output.position = float4(input.position, 0.0, 1.0);
  output.uv = input.uv;
  return output;
}

float4 pixelMain(PixelInput input) : SV_Target {
  return screenTexture.Sample(screenSampler, input.uv);
}

// 绿屏与黑白：按人眼的亮度权重把颜色换成亮度，绿屏再乘以绿色荧光粉的颜色，黑白不乘，黑还是黑。
// 带常量的着色器用“单色模式”选择：0 彩色、1 绿屏、2 黑白；monoAmount 是单色化的程度，monoTint 是荧光粉的颜色。
static const float3 phosphorWeights = float3(0.299, 0.587, 0.114);
static const float3 phosphorGreen = float3(0.2, 1.0, 0.25);

float monoAmount(float mode) { return saturate(mode); }
float3 monoTint(float mode) { return lerp(phosphorGreen, float3(1.0, 1.0, 1.0), saturate(mode - 1.0)); }

float4 greenMain(PixelInput input) : SV_Target {
  const float luma = dot(screenTexture.Sample(screenSampler, input.uv).rgb, phosphorWeights);
  return float4(luma * phosphorGreen, 1.0);
}

float4 grayMain(PixelInput input) : SV_Target {
  const float luma = dot(screenTexture.Sample(screenSampler, input.uv).rgb, phosphorWeights);
  return float4(luma, luma, luma, 1.0);
}

// 扫描线（电视效果）：纹理的每一行就是一条源扫描线，纵向只取行中心（不插值），输出像素在行内的相位决定亮度：
// 暗隙用余弦曲线（行与行之间最暗、行中心不暗，两端都不尖），指数越大暗隙越窄；越亮的像素暗隙越浅（光束随亮度变宽）；
// 横向可以做一点水平晕开（NTSC），可以叠一层荣光点（按输出像素的列往复红绿蓝轮流压暗两个通道）；
// level_9_1 的像素着色器拿不到屏幕位置，输出像素的列由纹理坐标乘以画面的宽度（像素）得到；
// scanParams[0] = (纹理宽, 纹理高, 暗隙深度, 暗隙宽窄指数)，
// scanParams[1] = (水平晕开 0 到 1, 亮度补偿, 单色模式 0 到 2, 效果强度 0 到 1)，
// scanParams[2] = (画面宽度（像素）, 荣光点深度, 光束随亮度变宽的程度, 0)。
// 效果强度由调用方按“每条源扫描线占几个设备像素”给出（不到 3 个时减弱，不到 1 个时没有，免得产生摩尔纹）。
cbuffer ScanlineConstants : register(b0) {
  float4 scanParams[3];
}

float4 scanlineMain(PixelInput input) : SV_Target {
  const float row = input.uv.y * scanParams[0].y;
  const float centerY = (floor(row) + 0.5) / scanParams[0].y;
  const float texelX = 0.5 / scanParams[0].x;
  const float3 center = screenTexture.Sample(screenSampler, float2(input.uv.x, centerY)).rgb;
  const float3 left = screenTexture.Sample(screenSampler, float2(input.uv.x - texelX, centerY)).rgb;
  const float3 right = screenTexture.Sample(screenSampler, float2(input.uv.x + texelX, centerY)).rgb;
  const float3 beam = lerp(center, center * 0.5 + (left + right) * 0.25, scanParams[1].x);
  const float gap = pow(max(cos(row * 6.2831853) * 0.5 + 0.5, 0.0001), scanParams[0].w);
  const float dark = gap * scanParams[0].z * scanParams[1].w * (1.0 - scanParams[2].z * dot(beam, phosphorWeights));
  const float column = frac(input.uv.x * scanParams[2].x / 3.0) * 3.0;
  const float3 pick = step(abs(column - float3(0.5, 1.5, 2.5)), float3(0.5, 0.5, 0.5));
  const float3 mask = 1.0 - scanParams[2].y * scanParams[1].w * (1.0 - pick);
  const float3 lit = saturate(beam * (1.0 - dark) * mask * scanParams[1].y);
  return float4(lerp(lit, dot(lit, phosphorWeights) * monoTint(scanParams[1].z), monoAmount(scanParams[1].z)), 1.0);
}

// 显像管（曲面）：模拟索尼特丽珑那样的显像管屏幕（只横向弯成圆柱面、纵向是平的，四角是圆角）、扫描线、荣光点与伪伽马，需要着色器模型 4（Direct3D 10 及以上的设备）；
// 曲面的几何参数（观看距离、曲率半径、圆角大小）是常量，“最大缩放”由调用方算好传进来（见 shared/screen/crt-geometry）；
// 横向用四点的 Lanczos 核插值，相邻的两条扫描线都影响当前像素，光束的宽度随颜色变化，纵向取三次样引。
// crtParams[0] = (纹理宽, 纹理高, 可见行数 / 画面高度（像素）, 画面宽度（像素）)，
// crtParams[1] = (画面在纹理里的起始纵坐标, 画面在纹理里的纵向范围, 每条扫描线占几行纹理, 是否曲面 0 或 1)，
// crtParams[2] = (显示宽高比的横向, 纵向, 最大缩放的横向偏移, 纵向偏移)，crtParams[3] = (最大缩放的倍数, 单色模式 0 到 2, 0, 0)。
cbuffer CrtConstants : register(b0) {
  float4 crtParams[4];
}

static const float crtGamma = 2.4;
static const float crtDistance = 3.0;
static const float crtRadius = 3.5;
static const float crtScanlineWeight = 0.3;
static const float crtDotMask = 0.3;
static const float crtInverseGammaPower = 1.0 / ((-0.7 * (1.0 - crtScanlineWeight) + 1.0) * (-0.5 * crtDotMask + 1.0)) - 1.25;
static const float crtPi = 3.141592653589;

// 从显示器平面上的点反推到圆柱面（竖直的轴）上对应的图像坐标：视线与圆柱面相交，横向取弧长，纵向取高度。
float2 crtBackward(float2 xy) {
  const float distance2 = crtDistance * crtDistance;
  const float discriminant = crtRadius * crtRadius * distance2 - xy.x * xy.x * crtDistance * (crtDistance + 2.0 * crtRadius);
  const float t = (crtDistance * (crtDistance + crtRadius) - sqrt(max(discriminant, 0.0))) / (xy.x * xy.x + distance2);
  return float2(crtRadius * asin(clamp(t * xy.x / crtRadius, -1.0, 1.0)), t * xy.y);
}

float3 crtFetch(float2 position) { return pow(screenTexture.SampleLevel(screenSampler, position, 0).rgb, crtGamma); }

// 扫描线对当前像素的影响：distance 是到这条扫描线中心的距离（以扫描线为单位），color 是这条扫描线在当前横向位置的颜色。
float3 crtScanlineWeights(float distance, float3 color) {
  const float3 width = 2.0 + 2.0 * pow(color, 4.0);
  const float3 weights = abs(distance) / crtScanlineWeight;
  return 1.4 * exp(-pow(weights * rsqrt(0.5 * width), width)) / (0.6 + 0.2 * width);
}

float3 crtInverseGamma(float3 color) {
  float3 circle = color - 1.0;
  circle *= circle;
  return lerp(sqrt(color), sqrt(1.0 - circle), crtInverseGammaPower);
}

float4 crtMain(PixelInput input) : SV_Target {
  const float2 aspect = crtParams[2].xy;
  const float3 stretch = float3(crtParams[2].zw, crtParams[3].x);
  const float2 textureSize = crtParams[0].xy;
  float2 xy = float2(input.uv.x, (input.uv.y - crtParams[1].x) / crtParams[1].y);
  float cornerValue = 1.0;
  if (crtParams[1].w > 0.5) {
    xy = crtBackward((xy - 0.5) * aspect * stretch.z + stretch.xy) / aspect + 0.5;
    // 曲面映射到画面之外的部分是黑的；不切四角的圆角，圆角是玻璃的事，画面在玻璃里面留了边
    const bool inside = xy.x >= 0.0 && xy.x <= 1.0 && xy.y >= 0.0 && xy.y <= 1.0;
    cornerValue = inside ? 1.0 : 0.0;
  }
  const float2 position = float2(xy.x, crtParams[1].x + xy.y * crtParams[1].y);
  const float2 lineFactor = float2(1.0, crtParams[1].z);
  const float2 ratioScale = (position * textureSize - 0.5) / lineFactor;
  float2 ratio = frac(ratioScale);
  const float2 snapped = (floor(ratioScale) * lineFactor + 0.5) / textureSize;
  const float2 one = lineFactor / textureSize;

  float4 coeffs = crtPi * float4(1.0 + ratio.x, ratio.x, 1.0 - ratio.x, 2.0 - ratio.x);
  coeffs = max(abs(coeffs), 0.00001);
  coeffs = 2.0 * sin(coeffs) * sin(coeffs / 2.0) / (coeffs * coeffs);
  coeffs /= dot(coeffs, float4(1.0, 1.0, 1.0, 1.0));
  const float3 col = saturate(crtFetch(snapped + float2(-one.x, 0.0)) * coeffs.x + crtFetch(snapped) * coeffs.y + crtFetch(snapped + float2(one.x, 0.0)) * coeffs.z + crtFetch(snapped + float2(2.0 * one.x, 0.0)) * coeffs.w);
  const float3 col2 = saturate(crtFetch(snapped + float2(-one.x, one.y)) * coeffs.x + crtFetch(snapped + float2(0.0, one.y)) * coeffs.y + crtFetch(snapped + one) * coeffs.z + crtFetch(snapped + float2(2.0 * one.x, one.y)) * coeffs.w);

  // 纵向三次采样求平均，减轻摩尔纹
  const float filtered = crtParams[0].z;
  float3 weights = crtScanlineWeights(ratio.y, col);
  float3 weights2 = crtScanlineWeights(1.0 - ratio.y, col2);
  ratio.y = ratio.y + 1.0 / 3.0 * filtered;
  weights = (weights + crtScanlineWeights(ratio.y, col)) / 3.0;
  weights2 = (weights2 + crtScanlineWeights(abs(1.0 - ratio.y), col2)) / 3.0;
  ratio.y = ratio.y - 2.0 / 3.0 * filtered;
  weights = weights + crtScanlineWeights(abs(ratio.y), col) / 3.0;
  weights2 = weights2 + crtScanlineWeights(abs(1.0 - ratio.y), col2) / 3.0;

  float3 result = (col * weights + col2 * weights2) * cornerValue;
  // 荣光点：输出像素的列交替偏绿与偏品红
  const float3 dotMask = lerp(float3(1.0, 1.0 - crtDotMask, 1.0), float3(1.0 - crtDotMask, 1.0, 1.0 - crtDotMask), floor(fmod(input.uv.x * crtParams[0].w, 2.0)));
  result = crtInverseGamma(result * dotMask);
  const float luma = dot(result, phosphorWeights);
  return float4(saturate(lerp(result, luma * monoTint(crtParams[3].y), monoAmount(crtParams[3].y))), 1.0);
}

// 毛玻璃：对画面纹理做 17 点采样的模糊（中心、内圈 8 点、外圈 8 点，权重 4:2:1），圆角矩形之外的像素丢弃（保持清晰）。
// glassParams[0].xy 是内圈半径对应的纹理坐标增量，外圈是它的两倍；共 17 次采样，在 level_9_1 的纹理指令上限之内；
// level_9_1 的像素着色器拿不到屏幕位置，所以由纹理坐标换算：像素位置 = glassParams[0].zw + uv * glassParams[1].xy；
// glassParams[1].zw 是圆角框的中心，glassParams[2].xy 是框的半宽半高减去圆角半径，glassParams[2].z 是圆角半径（像素，相对子窗口）；
// glassParams[3] = (1 减单色化的程度，单色化的程度乘荧光粉的颜色 rgb)，四个值都已除以采样的总权重 28；
// 彩色时是 (1, 0, 0, 0) / 28，绿屏和黑白时模糊后的画面也换成对应的明暗（这个着色器已接近 ps_2_0 的指令上限，所以由调用方算好）。
cbuffer GlassConstants : register(b0) {
  float4 glassParams[4];
}

float4 glassMain(PixelInput input) : SV_Target {
  const float2 pixel = glassParams[0].zw + input.uv * glassParams[1].xy;
  const float2 corner = abs(pixel - glassParams[1].zw) - glassParams[2].xy;
  clip(glassParams[2].z - length(max(corner, 0.0)));
  const float2 inner = glassParams[0].xy;
  const float2 outer = glassParams[0].xy * 2.0;
  const float2 diagonalInner = inner * 0.7071;
  const float2 diagonalOuter = outer * 0.7071;
  float4 sum = screenTexture.Sample(screenSampler, input.uv) * 4.0;
  sum += (screenTexture.Sample(screenSampler, input.uv + float2(inner.x, 0.0)) + screenTexture.Sample(screenSampler, input.uv - float2(inner.x, 0.0)) +
          screenTexture.Sample(screenSampler, input.uv + float2(0.0, inner.y)) + screenTexture.Sample(screenSampler, input.uv - float2(0.0, inner.y)) +
          screenTexture.Sample(screenSampler, input.uv + diagonalInner) + screenTexture.Sample(screenSampler, input.uv - diagonalInner) +
          screenTexture.Sample(screenSampler, input.uv + float2(diagonalInner.x, -diagonalInner.y)) + screenTexture.Sample(screenSampler, input.uv + float2(-diagonalInner.x, diagonalInner.y))) * 2.0;
  sum += screenTexture.Sample(screenSampler, input.uv + float2(outer.x, 0.0)) + screenTexture.Sample(screenSampler, input.uv - float2(outer.x, 0.0)) +
         screenTexture.Sample(screenSampler, input.uv + float2(0.0, outer.y)) + screenTexture.Sample(screenSampler, input.uv - float2(0.0, outer.y)) +
         screenTexture.Sample(screenSampler, input.uv + diagonalOuter) + screenTexture.Sample(screenSampler, input.uv - diagonalOuter) +
         screenTexture.Sample(screenSampler, input.uv + float2(diagonalOuter.x, -diagonalOuter.y)) + screenTexture.Sample(screenSampler, input.uv + float2(-diagonalOuter.x, diagonalOuter.y));
  const float3 total = sum.rgb;
  return float4(total * glassParams[3].x + dot(total, phosphorWeights) * glassParams[3].yzw, 1.0);
}

// 电视皮肤的装饰层：画在皮肤图、画面之上，输出预乘透明度的颜色。
// 弧形轮廓外的像素换回皮肤图，轮廓与内缩画面之间是黑色玻璃边；
// 机壳受光取当前帧（t1）对应边缘的颜色，沿轮廓向外指数衰减；电源灯最后叠加。
// decoParams[0] = (显示框宽高, 屏幕位置)，decoParams[1] = (屏幕宽高, 圆角, X 弯曲)，
// decoParams[2] = (Y 弯曲, 玻璃边厚度, 受光强度, 扩散范围)，
// decoParams[3] = (画面位置与宽高)，decoParams[4] = (画面裁剪上下, 单色模式, 0)，
// decoParams[5] = (灯中心, 灯半宽半高)，decoParams[6] = (灯圆角, 不透明度, 光晕衰减, 0)，
// decoParams[7] = (灯颜色 rgb, 光晕强度)。
Texture2D videoTexture : register(t1);

cbuffer DecorationConstants : register(b0) {
  float4 decoParams[8];
}

float skinDistance(float2 pixel) {
  const float2 screenHalf = decoParams[1].xy * 0.5;
  const float2 fromCenter = abs(pixel - (decoParams[0].zw + screenHalf));
  const float2 normalized = saturate(fromCenter / screenHalf);
  const float2 corner = fromCenter - (screenHalf - decoParams[1].z);
  const float rounded = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - decoParams[1].z;
  return rounded - decoParams[1].w * (1.0 - normalized.y * normalized.y) - decoParams[2].x * (1.0 - normalized.x * normalized.x);
}

float2 videoUv(float2 pixel) {
  const float u = (pixel.x - decoParams[3].x) / decoParams[3].z;
  const float v = decoParams[4].x + (pixel.y - decoParams[3].y) / decoParams[3].w * (decoParams[4].y - decoParams[4].x);
  return float2(saturate(u), clamp(v, decoParams[4].x, decoParams[4].y));
}

// 曲面画面预渲染：输出位置在内轮廓外接矩形里，反射到原始帧的纹理坐标。
float4 skinWarpMain(PixelInput input) : SV_Target {
  const float2 pixel = decoParams[3].xy + input.uv * decoParams[3].zw;
  const float2 innerHalf = max(decoParams[1].xy * 0.5 - decoParams[2].y, float2(1.0, 1.0));
  const float2 center = decoParams[0].zw + decoParams[1].xy * 0.5;
  const float2 base = (pixel - center) / innerHalf;
  const float2 bend = float2(decoParams[1].w, decoParams[2].x) / innerHalf;
  float2 uv = base;
  for (int iteration = 0; iteration < 4; ++iteration) {
    uv.x = base.x / (1.0 + bend.x * (1.0 - uv.y * uv.y));
    uv.y = base.y / (1.0 + bend.y * (1.0 - uv.x * uv.x));
  }
  const float2 source = float2((uv.x + 1.0) * 0.5, decoParams[4].x + (uv.y + 1.0) * 0.5 * (decoParams[4].y - decoParams[4].x));
  return screenTexture.Sample(screenSampler, source);
}

float4 bezelMain(PixelInput input) : SV_Target {
  const float2 pixel = input.uv * decoParams[0].xy;
  const float distance = skinDistance(pixel);
  const float3 color = videoTexture.Sample(screenSampler, videoUv(pixel)).rgb;
  const float luma = dot(color, phosphorWeights);
  const float3 tinted = lerp(color, luma * monoTint(decoParams[4].z), monoAmount(decoParams[4].z));
  const float falloff = exp2(-max(distance, 0.0) * 2.0 / max(decoParams[2].w, 1.0));
  return float4(tinted * (decoParams[2].z * saturate(distance * 2.0) * falloff), 0.0);
}

float4 decorationMain(PixelInput input) : SV_Target {
  const float2 pixel = input.uv * decoParams[0].xy;
  const float distance = skinDistance(pixel);
  const float restore = saturate(distance + 0.5);
  const float glass = (1.0 - restore) * saturate(distance + decoParams[2].y + 0.5);
  const float3 skin = screenTexture.Sample(screenSampler, input.uv).rgb;
  return float4(skin * restore, restore + glass);
}

float4 skinLedMain(PixelInput input) : SV_Target {
  const float2 pixel = input.uv * decoParams[0].xy;
  const float2 ledOffset = abs(pixel - decoParams[5].xy);
  const float2 ledCorner = ledOffset - (decoParams[5].zw - decoParams[6].x);
  const float ledDistance = length(max(ledCorner, 0.0)) + min(max(ledCorner.x, ledCorner.y), 0.0) - decoParams[6].x;
  const float coverage = saturate(0.5 - ledDistance) * decoParams[6].y;
  const float glow = exp2(-max(ledDistance, 0.0) * decoParams[6].z) * decoParams[7].w;
  return float4(decoParams[7].rgb * (coverage + glow), coverage);
}
