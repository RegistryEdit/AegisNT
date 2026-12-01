#pragma once
#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include <QImage>
#include <QFileInfo>
#include <QIcon>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <map>

namespace AegisNT {
class ImGuiFrameRenderer {
struct RestoreContext {
  ImGuiContext *Previous = ImGui::GetCurrentContext();
  ~RestoreContext() { ImGui::SetCurrentContext(Previous); }
};
public:
  ~ImGuiFrameRenderer() {
    if (!Ui)
      return;
    RestoreContext Restore;
    ImGui::SetCurrentContext(Ui);
    if (Restore.Previous == Ui) Restore.Previous = nullptr;
    ImGui::GetIO().BackendPlatformUserData = nullptr;
    if (ImGui::GetIO().BackendRendererUserData)
      ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext(Ui);
  }

  bool Initialize() {
    HRESULT Result = E_FAIL;
    for (auto Driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
      Result = D3D11CreateDevice(nullptr, Driver, nullptr,
          D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
          Device.ReleaseAndGetAddressOf(), nullptr, Context.ReleaseAndGetAddressOf());
      if (SUCCEEDED(Result))
        break;
    }
    if (FAILED(Result))
      return false;
    RestoreContext Restore;
    IMGUI_CHECKVERSION();
    Ui = ImGui::CreateContext();
    ImGui::SetCurrentContext(Ui);
    ImGuiIO &Io = ImGui::GetIO();
    Io.IniFilename = nullptr;
    Io.LogFilename = nullptr;
    const QString Fonts = qEnvironmentVariable("WINDIR") + "/Fonts/";
    const QString Font = Fonts + "segoeui.ttf";
    if (QFileInfo::exists(Font))
      Io.Fonts->AddFontFromFileTTF(Font.toUtf8().constData());
    if (Io.Fonts->Fonts.empty())
      Io.Fonts->AddFontDefault();
    // ImGui 按需栅格化字形，星期和自定义文字共用系统中文字体。
    ImFontConfig Fallback;
    Fallback.MergeMode = true;
    for (const char *Name : {"msyh.ttc", "Deng.ttf", "simsun.ttc"}) {
      const QString Path = Fonts + QString::fromLatin1(Name);
      if (QFileInfo::exists(Path) && Io.Fonts->AddFontFromFileTTF(
              Path.toUtf8().constData(), 0.0f, &Fallback))
        break;
    }
    return ImGui_ImplDX11_Init(Device.Get(), Context.Get()) &&
           ImGui_ImplDX11_CreateDeviceObjects();
  }

  template<class Callback>
  void Input(Callback Apply) {
    if (!Ui) return;
    RestoreContext Restore;
    ImGui::SetCurrentContext(Ui);
    Apply(ImGui::GetIO());
  }

  // Keep the Qt icon's own cache key: callers can share one icon across many
  // rows without rasterizing or uploading it again each frame.
  quint64 IconTexture(const QIcon &Icon, int Pixels = 32) {
    if (!Device || Icon.isNull()) return 0;
    Pixels = std::clamp(Pixels, 16, 512);
    const auto Key = std::make_pair(Icon.cacheKey(), Pixels);
    if (auto It = IconTextures.find(Key); It != IconTextures.end()) {
      It->second.LastFrame = FrameNumber;
      return quint64(reinterpret_cast<uintptr_t>(It->second.View.Get()));
    }
    const QImage Image = Icon.pixmap(Pixels, Pixels).toImage().convertToFormat(QImage::Format_RGBA8888);
    if (Image.isNull()) return 0;
    D3D11_TEXTURE2D_DESC Desc{};
    Desc.Width = Image.width();
    Desc.Height = Image.height();
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.Usage = D3D11_USAGE_IMMUTABLE;
    Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA Data{Image.constBits(), UINT(Image.bytesPerLine()), 0};
    Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture;
    CachedIcon Entry;
    if (FAILED(Device->CreateTexture2D(&Desc, &Data, Texture.GetAddressOf())) ||
        FAILED(Device->CreateShaderResourceView(Texture.Get(), nullptr, Entry.View.GetAddressOf())))
      return 0;
    Entry.LastFrame = FrameNumber;
    const auto Result = quint64(reinterpret_cast<uintptr_t>(Entry.View.Get()));
    IconTextures.emplace(Key, std::move(Entry));
    return Result;
  }

  template<class Callback>
  QImage Frame(QSize Pixels, QSize Logical, float Delta, Callback Draw) {
    if (Pixels != TargetSize && !CreateTarget(Pixels))
      return {};
    ++FrameNumber;
    // Evict only between frames, after the preceding draw lists were consumed.
    // This avoids releasing a texture that another row still uses this frame.
    if (IconTextures.size() > 512) {
      while (IconTextures.size() > 256) {
        auto Oldest = std::min_element(IconTextures.begin(), IconTextures.end(),
            [](const auto &A, const auto &B) { return A.second.LastFrame < B.second.LastFrame; });
        IconTextures.erase(Oldest);
      }
    }
    RestoreContext Restore;
    ImGui::SetCurrentContext(Ui);
    ImGuiIO &Io = ImGui::GetIO();
    Io.DisplaySize = ImVec2(float(Logical.width()), float(Logical.height()));
    Io.DisplayFramebufferScale = ImVec2(Pixels.width() / Io.DisplaySize.x,
                                        Pixels.height() / Io.DisplaySize.y);
    Io.DeltaTime = Delta;
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    Draw();
    ImGui::Render();
    const float Clear[4]{};
    Context->OMSetRenderTargets(1, TargetView.GetAddressOf(), nullptr);
    Context->ClearRenderTargetView(TargetView.Get(), Clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    Context->OMSetRenderTargets(0, nullptr, nullptr);

    // Qt composites the premultiplied BGRA image into the window backing store.
    Context->CopyResource(Readback.Get(), Target.Get());
    D3D11_MAPPED_SUBRESOURCE Mapped{};
    if (FAILED(Context->Map(Readback.Get(), 0, D3D11_MAP_READ, 0, &Mapped)))
      return {};
    const QImage View(static_cast<const uchar *>(Mapped.pData), Pixels.width(),
                      Pixels.height(), Mapped.RowPitch, QImage::Format_ARGB32_Premultiplied);
    QImage Image = View.copy();
    Context->Unmap(Readback.Get(), 0);
    return Image;
  }

private:
  struct CachedIcon {
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> View;
    quint64 LastFrame = 0;
  };
  bool CreateTarget(QSize Pixels) {
    D3D11_TEXTURE2D_DESC Desc{};
    Desc.Width = Pixels.width();
    Desc.Height = Pixels.height();
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(Device->CreateTexture2D(&Desc, nullptr, Target.ReleaseAndGetAddressOf())) ||
        FAILED(Device->CreateRenderTargetView(Target.Get(), nullptr, TargetView.ReleaseAndGetAddressOf())))
      return false;
    Desc.BindFlags = 0;
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(Device->CreateTexture2D(&Desc, nullptr, Readback.ReleaseAndGetAddressOf())))
      return false;
    TargetSize = Pixels;
    return true;
  }

  Microsoft::WRL::ComPtr<ID3D11Device> Device;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> Context;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> Target, Readback;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> TargetView;
  QSize TargetSize;
  ImGuiContext *Ui = nullptr;
  std::map<std::pair<qint64, int>, CachedIcon> IconTextures;
  quint64 FrameNumber = 0;
};
} // namespace AegisNT
