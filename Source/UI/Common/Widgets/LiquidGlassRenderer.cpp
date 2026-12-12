#include "LiquidGlassRenderer.h"
#include "ThemeShaders.h"

#include <QCache>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QPointer>
#include <QSurfaceFormat>
#include <QThread>
#include <QVector2D>
#include <QVector4D>
#include <algorithm>
#include <cmath>
#include <memory>

namespace LiquidGlass {
namespace {

constexpr char VertexSource[] = R"GLSL(
#version 120
attribute vec2 Position;
varying vec2 Uv;
void main() {
  Uv = Position * 0.5 + 0.5;
  gl_Position = vec4(Position, 0.0, 1.0);
}
)GLSL";

constexpr char BlurSource[] = R"GLSL(
#version 120
uniform sampler2D Source;
uniform vec2 Step;
varying vec2 Uv;
void main() {
  vec4 Color = texture2D(Source, Uv) * 0.227027;
  Color += texture2D(Source, Uv + Step * 1.384615) * 0.316216;
  Color += texture2D(Source, Uv - Step * 1.384615) * 0.316216;
  Color += texture2D(Source, Uv + Step * 3.230769) * 0.070270;
  Color += texture2D(Source, Uv - Step * 3.230769) * 0.070270;
  gl_FragColor = Color;
}
)GLSL";

constexpr char LensSource[] = R"GLSL(
#version 120
uniform sampler2D Sharp;
uniform sampler2D Frosted;
uniform vec2 Size;
uniform vec2 Origin;
uniform vec2 BackdropSize;
uniform vec4 Tint;
uniform vec3 Accent;
uniform float Radius;
uniform float Dpr;
uniform float Dark;
uniform float Textured;
varying vec2 Uv;

vec4 Over(vec4 Front, vec4 Back) {
  return Front + Back * (1.0 - Front.a);
}
vec4 Film(vec3 Color, float Alpha) {
  return vec4(Color * Alpha, Alpha);
}
float LightBand(float Offset, float Width) {
  float X = Offset / Width;
  return exp(-0.5 * X * X);
}
void main() {
  vec2 Point = Uv * Size;
  vec2 HalfSize = Size * 0.5 - vec2(0.5);
  vec2 P = Point - Size * 0.5;
  vec2 Q = abs(P) - HalfSize + vec2(Radius);
  float Distance = length(max(Q, 0.0)) + min(max(Q.x, Q.y), 0.0) - Radius;
  float Aa = 0.75 / Dpr;
  float Coverage = 1.0 - smoothstep(-Aa, Aa, Distance);
  vec2 Normal;
  if (max(Q.x, Q.y) > 0.0)
    Normal = normalize(max(Q, vec2(0.0001))) * sign(P);
  else
    Normal = Q.x > Q.y ? vec2(sign(P.x), 0.0) : vec2(0.0, sign(P.y));

  float Band = clamp(min(Size.x, Size.y) * 0.18, 6.0, 18.0);
  float Edge = 1.0 - smoothstep(0.0, Band, -Distance);
  vec2 Bend = -Normal * sin(Edge * 1.570796) * 10.0;
  vec2 SourceUv = (Origin + Point) / BackdropSize;
  vec2 SoftUv = SourceUv;
  float Detail = Edge * Edge * 0.72;
  float Dispersion = 0.0;
  if (Textured > 0.5) {
    float Ior = mix(1.46, 1.42, Dark);
    vec3 Surface = vec3(Normal * Edge, sqrt(max(1.0 - Edge * Edge, 0.0)));
    vec3 Ray = refract(vec3(0.0, 0.0, -1.0), Surface, 1.0 / Ior);
    Bend = Ray.xy * min(Band, mix(14.0, 12.5, Dark));
    SoftUv += mix(0.5, 0.42, Dark) * Bend / BackdropSize;
    Detail = clamp(Detail + mix(0.12, 0.10, Dark), 0.0, 0.92);
    Dispersion = Edge * Edge * mix(1.4, 2.0, Dark);
  }
  vec2 BentUv = (Origin + Point + Bend) / BackdropSize;
  vec4 SharpSample = texture2D(Sharp, BentUv);
  if (Dispersion > 0.05) {
    vec2 PrismShift = Normal * (Dispersion / BackdropSize);
    SharpSample.r = texture2D(Sharp, BentUv + PrismShift).r;
    SharpSample.b = texture2D(Sharp, BentUv - PrismShift).b;
  }
  vec4 Back = mix(texture2D(Frosted, SoftUv), SharpSample, Detail) * Textured;
  float BodyTint = Tint.a * mix(0.55, 0.72, Dark) * (1.0 - Edge * 0.28);
  vec4 Color = Over(Film(Tint.rgb, BodyTint), Back * 0.92);
  float Diagonal = clamp((Uv.x + Uv.y) * 0.5, 0.0, 1.0);
  float TopSheen = exp(-Uv.y * mix(4.2, 3.6, Dark)) * (1.0 - Edge * 0.45);
  Color = Over(Film(vec3(1.0), (1.0 - Diagonal) * mix(0.020, 0.036, Dark) + TopSheen * mix(0.014, 0.048, Dark)), Color);
  Color = Over(Film(Accent, Edge * Edge * mix(0.022, 0.060, Dark)), Color);
  float Light = clamp(dot(Normal, normalize(vec2(-0.65, -0.76))) * 0.5 + 0.5, 0.0, 1.0);
  float Key = smoothstep(0.0, 1.0, dot(Normal, normalize(vec2(0.12, -0.58) - Uv)));
  float Bounce = smoothstep(0.15, 1.0, dot(Normal, normalize(vec2(1.06, 1.32) - Uv)));
  float Depth = -Distance;
  if (Dark < 0.5) {
    // Broad light from above and a weaker reflection on the opposite bevel.
    float Shadow = LightBand(Depth - mix(2.9, 2.1, Key), mix(1.32, 0.88, Key));
    Color = Over(Film(vec3(0.16, 0.23, 0.31), Shadow * (0.073 + 0.048 * Key + 0.067 * Bounce)), Color);
    float ReturnLight = LightBand(Depth - 4.3, 1.12) * Bounce;
    Color = Over(Film(mix(vec3(0.96, 0.985, 1.0), Accent, 0.08), ReturnLight * 0.34), Color);
    // Use the pixel footprint to soften subpixel crests at fractional display scales.
    float Crest = LightBand(Depth - mix(0.9, 0.55, Key), sqrt(0.25 + Aa * Aa / 3.0));
    Color = Over(Film(vec3(1.0), Crest * (0.16 + 0.69 * Key + 0.30 * Bounce)), Color);
  } else {
    // Deep glass inner shadow + luminous specular crest + soft accent bounce.
    float Inner = LightBand(Depth - mix(3.2, 2.2, Key), mix(1.55, 1.05, Key));
    Color = Over(Film(vec3(0.03, 0.05, 0.10), Inner * (0.16 + 0.10 * (1.0 - Light))), Color);
    float ReturnLight = LightBand(Depth - 4.2, 1.35) * Bounce;
    Color = Over(Film(mix(vec3(0.74, 0.86, 1.0), Accent, 0.32), ReturnLight * 0.20), Color);
    float Crest = LightBand(Depth - mix(0.85, 0.55, Key), sqrt(0.28 + Aa * Aa / 3.0));
    vec3 RimTint = mix(vec3(0.84, 0.92, 1.0), vec3(1.0), Key * 0.75);
    Color = Over(Film(RimTint, Crest * (0.11 + 0.46 * Key + 0.18 * Bounce)), Color);
  }
  gl_FragColor = Color * Coverage;
}
)GLSL";

// 整窗背景共用离屏上下文与四边形；程序按需编译，资源与镜片缓存独立。
constexpr char ThemeSource[] = R"GLSL(
#version 120
varying vec2 Uv;
uniform int Style;
uniform float Time;
uniform float Aspect;
uniform float Dark;
uniform vec3 Base;
uniform vec3 Accent;

float gaussian(float x) { return exp(-x*x); }

vec3 aurora(vec2 p) {
  float t = Time * 0.15;
  vec3 mint = mix(vec3(0.34,0.83,0.73), vec3(0.08,0.80,0.60), Dark);
  vec3 violet = mix(vec3(0.68,0.56,0.91), vec3(0.55,0.36,0.91), Dark);
  vec3 c = mix(Base, Accent, 0.09);
  for (int i=0; i<3; ++i) {
    float k = float(i);
    float y = 0.28 + k*0.20 - p.x*0.44
        + 0.17*sin(p.x*4.8 + t + k*1.3) + 0.055*sin(p.x*10.0 - t*0.58 + k);
    float d = p.y-y;
    float curtain = 0.78 + 0.22*sin(p.x*23.0+1.7*sin(p.x*8.0+t)+k);
    float glow = gaussian(d*5.5)*0.26 + gaussian(d*(d>0.0?18.0:8.0))*0.47*curtain;
    c = mix(c, mix(mint,violet,k*0.48), glow);
  }
  return c;
}

vec3 silk(vec2 p) {
  float t = Time*0.13;
  float warp = p.y + p.x*0.42 + 0.16*sin(p.x*3.2 + t)
               + 0.065*sin(5.4*p.y - 2.3*p.x - t*0.6);
  float fold = sin(warp*13.0 + 0.82*sin(warp*8.0-t*0.42));
  vec3 shade = mix(vec3(0.66,0.53,0.48), vec3(0.085,0.065,0.075), Dark);
  vec3 pearl = mix(vec3(1.0,0.98,0.90), vec3(0.87,0.66,0.50), Dark);
  vec3 c = mix(Base, shade, 0.21 + 0.36*(0.5-0.5*fold));
  c = mix(c, Accent, 0.08 + 0.10*gaussian((fold+0.22)*3.4));
  return mix(c, pearl, 0.21*(0.5+0.5*fold) + 0.45*gaussian((fold-0.74)*4.8));
}

vec3 contour(vec2 p) {
  float t = Time*0.12;
  float field = 0.60*sin(4.4*p.x + 1.2*sin(3.0*p.y+t))
              + 0.54*cos(5.4*p.y - 0.75*p.x + t*0.68)
              + 0.24*sin(6.4*p.x + 5.7*p.y - t*0.8);
  float h = field*4.1;
  float aa = max(fwidth(h),0.007);
  float line = 1.0-smoothstep(aa*0.4, aa*1.55, abs(fract(h+0.5)-0.5));
  float indexLine = 1.0-smoothstep(aa*0.22,aa*0.75,abs(fract(h*0.25+0.5)-0.5));
  vec3 c = mix(Base, Accent, 0.08+0.085*field);
  return mix(c, Accent, clamp(0.42*line + 0.30*indexLine, 0.0, 0.74));
}

void main() {
  vec2 p = vec2((Uv.x-0.5)*Aspect, Uv.y);
  vec3 c;
  if (Style == 1) c = aurora(p);
  else if (Style == 2) c = silk(p);
  else c = contour(p);
  gl_FragColor = vec4(c,1.0);
}
)GLSL";

// 离屏绘制结束后恢复调用方上下文，避免干扰同一窗口中的其他 GL 控件。
class ContextScope final {
public:
  ContextScope(QOpenGLContext &Context, QSurface *Surface)
      : Previous(QOpenGLContext::currentContext()),
        PreviousSurface(Previous ? Previous->surface() : nullptr), Current(Context),
        Active(Context.makeCurrent(Surface)) {}
  ~ContextScope() {
    if (!Active)
      return;
    Current.doneCurrent();
    if (Previous && PreviousSurface)
      Previous->makeCurrent(PreviousSurface);
  }
  explicit operator bool() const { return Active; }
private:
  QOpenGLContext *Previous;
  QSurface *PreviousSurface;
  QOpenGLContext &Current;
  bool Active;
};

struct BackdropTexture {
  GLuint Sharp = 0;
  QOpenGLContext *Owner = nullptr;
  QSizeF LogicalSize;
  std::unique_ptr<QOpenGLFramebufferObject> Frosted;
  ~BackdropTexture() {
    if (Sharp && QOpenGLContext::currentContext() == Owner)
      QOpenGLContext::currentContext()->functions()->glDeleteTextures(1, &Sharp);
  }
};

class Renderer final : public QObject, protected QOpenGLFunctions {
public:
  explicit Renderer(QObject *Parent) : QObject(Parent) { RetryClock.start(); }
  ~Renderer() override {
    ContextScope Scope(Context, &Surface);
    ReleaseResources(bool(Scope));
  }

  QImage Render(const LensParameters &Parameters, const QPixmap &Wallpaper) {
    if (Parameters.Size.isEmpty() || !std::isfinite(Parameters.Dpr) || Parameters.Dpr <= 0.0)
      return {};
    const QString Key = QStringLiteral("%1/%2/%3/%4/%5/%6/%7/%8/%9/%10")
        .arg(Parameters.Size.width()).arg(Parameters.Size.height())
        .arg(QString::number(Parameters.Dpr, 'g', 16))
        .arg(QString::number(Parameters.Radius, 'g', 16))
        .arg(Parameters.Tint.rgba()).arg(Parameters.Accent.rgba()).arg(Parameters.Dark)
        .arg(Parameters.Origin.x()).arg(Parameters.Origin.y()).arg(Wallpaper.cacheKey());
    if (const QImage *Cached = Lenses.object(Key))
      return *Cached;
    if (!Initialize())
      return {};
    ContextScope Scope(Context, &Surface);
    if (!Scope) {
      Ready = false;
      LastFailure = RetryClock.elapsed();
      return {};
    }
    const QSize DeviceSize(qRound(Parameters.Size.width() * Parameters.Dpr),
                           qRound(Parameters.Size.height() * Parameters.Dpr));
    if (DeviceSize.isEmpty() || DeviceSize.width() > MaxTextureSize ||
        DeviceSize.height() > MaxTextureSize)
      return {};
    if (!Target || Target->size() != DeviceSize) {
      Target = CreateTarget(DeviceSize);
      if (!Target)
        return {};
    }
    const BackdropTexture *Backdrop = nullptr;
    if (!Wallpaper.isNull()) {
      Backdrop = PrepareBackdrop(Wallpaper);
      if (!Backdrop)
        return {};
    }
    Target->bind();
    LensProgram->bind();
    BindTexture(0, Backdrop ? Backdrop->Sharp : 0);
    BindTexture(1, Backdrop ? Backdrop->Frosted->texture() : 0);
    LensProgram->setUniformValue("Sharp", 0);
    LensProgram->setUniformValue("Frosted", 1);
    LensProgram->setUniformValue("Size", QVector2D(float(Parameters.Size.width()),
                                                  float(Parameters.Size.height())));
    LensProgram->setUniformValue("Origin", QVector2D(Parameters.Origin));
    LensProgram->setUniformValue("BackdropSize", Backdrop
        ? QVector2D(float(Backdrop->LogicalSize.width()), float(Backdrop->LogicalSize.height()))
        : QVector2D(1.0f, 1.0f));
    const QColor &Tint = Parameters.Tint;
    LensProgram->setUniformValue("Tint", QVector4D(float(Tint.redF()), float(Tint.greenF()),
                                                  float(Tint.blueF()), float(Tint.alphaF())));
    const QColor &Accent = Parameters.Accent;
    LensProgram->setUniformValue("Accent", QVector3D(float(Accent.redF()), float(Accent.greenF()),
                                                    float(Accent.blueF())));
    LensProgram->setUniformValue("Radius", float(Parameters.Radius));
    LensProgram->setUniformValue("Dpr", float(Parameters.Dpr));
    LensProgram->setUniformValue("Dark", Parameters.Dark ? 1.0f : 0.0f);
    LensProgram->setUniformValue("Textured", Backdrop ? 1.0f : 0.0f);
    Draw(DeviceSize);
    LensProgram->release();
    if (glGetError() != GL_NO_ERROR)
      return {};
    // 上传图像的首行与 FBO 的 y=0 一致，读回时不再垂直翻转。
    // Shader 输出已预乘；仅重标格式，不能再次预乘半透明边缘。
    QImage Result = Target->toImage(false);
    Result.reinterpretAsFormat(QImage::Format_ARGB32_Premultiplied);
    Result.setDevicePixelRatio(Parameters.Dpr);
    Target->release();
    BindTexture(1, 0);
    BindTexture(0, 0);
    ++Frames;
    // 同尺寸的设置行复用读回结果；缩放时每种几何只发生一次 GPU 同步。
    const int Cost = std::max(1, int(Result.sizeInBytes() / 1024));
    Lenses.insert(Key, new QImage(Result), Cost);
    return Result;
  }

  QImage RenderTheme(ThemeShaders::Style Effect, const QSize &Pixels, float Aspect,
                     const QColor &Base, const QColor &Accent, bool Dark, float Seconds) {
    if (Pixels.isEmpty() || !Initialize())
      return {};
    ContextScope Scope(Context, &Surface);
    if (!Scope || ThemeProgramFailed)
      return {};
    if (!ThemeProgram) {
      ThemeProgram = CreateProgram(ThemeSource);
      ThemeProgramFailed = !ThemeProgram;
      if (ThemeProgramFailed)
        return {};
    }
    auto *ThemeTarget = ThemeTargets.object(Pixels);
    if (!ThemeTarget) {
      auto Buffer = CreateTarget(Pixels);
      if (!Buffer)
        return {};
      ThemeTarget = Buffer.get();
      const int KiB = std::max(1, Pixels.width() * Pixels.height() / 256);
      if (!ThemeTargets.insert(Pixels, Buffer.release(), KiB))
        return {};
    }
    if (!ThemeTarget->bind() || !ThemeProgram->bind())
      return {};
    const auto Rgb = [](const QColor &C) {
      return QVector3D(float(C.redF()), float(C.greenF()), float(C.blueF()));
    };
    ThemeProgram->setUniformValue("Style", int(Effect));
    ThemeProgram->setUniformValue("Base", Rgb(Base));
    ThemeProgram->setUniformValue("Accent", Rgb(Accent));
    ThemeProgram->setUniformValue("Dark", Dark ? 1.0f : 0.0f);
    ThemeProgram->setUniformValue("Time", Seconds);
    ThemeProgram->setUniformValue("Aspect", Aspect);
    Draw(Pixels);
    QImage Image = ThemeTarget->toImage(false);
    ThemeProgram->release();
    ThemeTarget->release();
    return Image;
  }

  QString Description() { Initialize(); return Driver; }
  quint64 Count() const { return Frames; }

private:
  void ReleaseResources(bool Current) {
    ThemeTargets.clear();
    ThemeProgram.reset();
    ThemeProgramFailed = false;
    Backdrops.clear();
    Target.reset();
    BlurProgram.reset();
    LensProgram.reset();
    if (Current && Vertices)
      glDeleteBuffers(1, &Vertices);
    Vertices = 0;
  }

  bool Initialize() {
    if (Ready && Context.isValid())
      return true;
    if (Attempts >= 3 || (Attempts > 0 && RetryClock.elapsed() - LastFailure < 1000))
      return false;
    if (Attempts > 0) {
      ContextScope Scope(Context, &Surface);
      ReleaseResources(bool(Scope));
    }
    Surface.destroy();
    ++Attempts;
    Ready = false;
    QSurfaceFormat Format;
    Format.setRenderableType(QSurfaceFormat::OpenGL);
    Format.setVersion(2, 0);
    Format.setAlphaBufferSize(8);
    Format.setDepthBufferSize(0);
    Format.setStencilBufferSize(0);
    Context.setFormat(Format);
    if (!Context.create())
      return Fail(QStringLiteral("OpenGL context creation failed"));
    Surface.setFormat(Context.format());
    Surface.create();
    ContextScope Scope(Context, &Surface);
    if (!Surface.isValid() || !Scope)
      return Fail(QStringLiteral("OpenGL offscreen surface unavailable"));
    initializeOpenGLFunctions();
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &MaxTextureSize);
    Driver = QString::fromLatin1(reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
    BlurProgram = CreateProgram(BlurSource);
    LensProgram = CreateProgram(LensSource);
    if (!BlurProgram || !LensProgram)
      return Fail(QStringLiteral("liquid glass shader compilation failed"));
    constexpr GLfloat Quad[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    glGenBuffers(1, &Vertices);
    glBindBuffer(GL_ARRAY_BUFFER, Vertices);
    glBufferData(GL_ARRAY_BUFFER, sizeof(Quad), Quad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    if (!Vertices || glGetError() != GL_NO_ERROR)
      return Fail(QStringLiteral("OpenGL vertex buffer allocation failed"));
    Ready = true;
    return Ready;
  }

  bool Fail(const QString &Reason) {
    LastFailure = RetryClock.elapsed();
    Driver = QStringLiteral("QWidget fallback: ") + Reason;
    qWarning().noquote() << "LiquidGlass:" << Reason;
    return false;
  }

  std::unique_ptr<QOpenGLShaderProgram> CreateProgram(const char *Fragment) {
    auto Program = std::make_unique<QOpenGLShaderProgram>();
    if (!Program->addShaderFromSourceCode(QOpenGLShader::Vertex, VertexSource) ||
        !Program->addShaderFromSourceCode(QOpenGLShader::Fragment, Fragment)) {
      qWarning().noquote() << Program->log();
      return {};
    }
    Program->bindAttributeLocation("Position", 0);
    if (!Program->link()) {
      qWarning().noquote() << Program->log();
      return {};
    }
    return Program;
  }

  std::unique_ptr<QOpenGLFramebufferObject> CreateTarget(const QSize &Size) {
    auto Buffer = std::make_unique<QOpenGLFramebufferObject>(Size);
    if (!Buffer->isValid())
      return {};
    BindTexture(0, Buffer->texture());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return Buffer;
  }

  void BindTexture(int Unit, GLuint Texture) {
    glActiveTexture(GL_TEXTURE0 + Unit);
    glBindTexture(GL_TEXTURE_2D, Texture);
  }

  void Draw(const QSize &Size) {
    glViewport(0, 0, Size.width(), Size.height());
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glBindBuffer(GL_ARRAY_BUFFER, Vertices);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
  }

  const BackdropTexture *PrepareBackdrop(const QPixmap &Wallpaper) {
    const qint64 Key = Wallpaper.cacheKey();
    if (const auto *Cached = Backdrops.object(Key))
      return Cached;
    QImage Image = Wallpaper.toImage().convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    const int TextureLimit = std::min(MaxTextureSize, 3072);
    if (Image.width() > TextureLimit || Image.height() > TextureLimit)
      Image = Image.scaled(TextureLimit, TextureLimit, Qt::KeepAspectRatio,
                           Qt::SmoothTransformation);
    auto Texture = std::make_unique<BackdropTexture>();
    Texture->Owner = &Context;
    Texture->LogicalSize = Wallpaper.deviceIndependentSize();
    glGenTextures(1, &Texture->Sharp);
    if (!Texture->Sharp)
      return nullptr;
    BindTexture(0, Texture->Sharp);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, Image.width(), Image.height(), 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, Image.constBits());
    if (glGetError() != GL_NO_ERROR)
      return nullptr;
    QSize BlurSize(std::max(1, qRound(Texture->LogicalSize.width() / 3.0)),
                   std::max(1, qRound(Texture->LogicalSize.height() / 3.0)));
    if (BlurSize.width() > 1024 || BlurSize.height() > 1024)
      BlurSize.scale(1024, 1024, Qt::KeepAspectRatio);
    auto Horizontal = CreateTarget(BlurSize);
    Texture->Frosted = CreateTarget(BlurSize);
    if (!Horizontal || !Texture->Frosted)
      return nullptr;
    BlurProgram->bind();
    BlurProgram->setUniformValue("Source", 0);
    Horizontal->bind();
    BindTexture(0, Texture->Sharp);
    BlurProgram->setUniformValue("Step", QVector2D(1.5f / float(BlurSize.width()), 0.0f));
    Draw(BlurSize);
    Texture->Frosted->bind();
    BindTexture(0, Horizontal->texture());
    BlurProgram->setUniformValue("Step", QVector2D(0.0f, 1.5f / float(BlurSize.height())));
    Draw(BlurSize);
    Texture->Frosted->release();
    BlurProgram->release();
    if (glGetError() != GL_NO_ERROR)
      return nullptr;
    // QCache 的成本单位为 KiB，纹理尺寸受限以保证单项不会超出预算。
    const int Cost = int(std::max<qint64>(1,
        (Image.sizeInBytes() + qint64(BlurSize.width()) * BlurSize.height() * 4) / 1024));
    auto *Result = Texture.release();
    Backdrops.insert(Key, Result, Cost);
    return Result;
  }

  QOpenGLContext Context;
  QOffscreenSurface Surface;
  QCache<qint64, BackdropTexture> Backdrops{65536};
  QCache<QString, QImage> Lenses{16384};
  std::unique_ptr<QOpenGLShaderProgram> BlurProgram;
  std::unique_ptr<QOpenGLShaderProgram> LensProgram;
  std::unique_ptr<QOpenGLFramebufferObject> Target;
  std::unique_ptr<QOpenGLShaderProgram> ThemeProgram;
  QCache<QSize, QOpenGLFramebufferObject> ThemeTargets{24576};
  bool ThemeProgramFailed = false;
  GLuint Vertices = 0;
  GLint MaxTextureSize = 0;
  quint64 Frames = 0;
  QElapsedTimer RetryClock;
  qint64 LastFailure = 0;
  int Attempts = 0;
  bool Ready = false;
  QString Driver;
};

Renderer *SharedRenderer() {
  auto *Application = QCoreApplication::instance();
  if (!Application || QThread::currentThread() != Application->thread())
    return nullptr;
  // ZZKEEP0010370000ZZ 在 ZZKEEP0010370001ZZ 销毁时清空，GL 资源在 ZZKEEP0010370002ZZ 平台插件退出前释放。
  static QPointer<Renderer> Instance;
  if (!Instance)
    Instance = new Renderer(Application);
  return Instance;
}

} // 命名空间

QImage RenderLens(const LensParameters &Parameters, const QPixmap &Wallpaper) {
  if (auto *Instance = SharedRenderer())
    return Instance->Render(Parameters, Wallpaper);
  return {};
}

QString RendererDescription() {
  if (auto *Instance = SharedRenderer())
    return Instance->Description();
  return QStringLiteral("QWidget fallback: no GUI thread");
}

quint64 RenderCount() {
  if (auto *Instance = SharedRenderer())
    return Instance->Count();
  return 0;
}

} // 命名空间 LiquidGlass


QImage ThemeShaders::Render(Style Effect, const QSize &Pixels, float Aspect,
                            const QColor &Base, const QColor &Accent, bool Dark, float Seconds) {
  if (auto *Instance = LiquidGlass::SharedRenderer())
    return Instance->RenderTheme(Effect, Pixels, Aspect, Base, Accent, Dark, Seconds);
  return {};
}
