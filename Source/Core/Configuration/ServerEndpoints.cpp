#include "ServerEndpoints.h"

#include "Source/Core/Runtime/RuntimePaths.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QUrl>

#include <iterator>
#include <mutex>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// 认证/聊天服务地址解析。
//
// 历史问题：地址是编译期常量（38.246.249.137:8888），与注入器读取的
// <loader>/Data/Config.json 里的 ZZKEEP0004090000ZZ.Address 完全脱钩。注入器
// 把凭据发往 localhost:8888，DLL 却把同一份凭据发往远端地址，于是注入
// 登录必然失败并降级 guest——界面显示「未登录」。
//
// 解析优先级（先到先用）：
//   1. ZZKEEP0004100000ZZ()：注入器经 ZZKEEP0004100001ZZ 传 --server <url>，
//      或调用方显式指定；
//   2. 环境变量 ZZKEEP0004110000ZZ；
//   3. <运行目录>/Data/Config.json 的 ZZKEEP0004120000ZZ.Address；
//   4. 编译期默认值（ZZKEEP0004130000ZZ 时为本机 8888）。
//
// 每次调用都重新解析（配置文件很小），因此运行中修改 Config.json 立即生效，
// 不需要重启；override 只在显式设置/清除时变化。

namespace AegisNT::ServerEndpoints {
namespace {

#ifdef AEGISNT_LOCAL_SERVICE_ENDPOINTS
constexpr const char *KDefaultAddress = "http://127.0.0.1:8888";
constexpr const char *KDefaultChatHost = "127.0.0.1";
constexpr quint16 KDefaultChatPort = 1146;
#else
constexpr const char *KDefaultAddress = "http://38.246.249.137:8888";
constexpr const char *KDefaultChatHost = "38.246.249.137";
constexpr quint16 KDefaultChatPort = 1145;
#endif

struct OverrideState {
  std::mutex Lock;
  QString Address;  // 空 = 未覆盖
};

OverrideState &State() {
  static OverrideState Instance;
  return Instance;
}

// 去掉首尾空白与结尾斜杠：请求路径统一由调用方拼接（"/Login"）。
QString NormalizedAddress(QString Address) {
  Address = Address.trimmed();
  while (Address.endsWith(QLatin1Char('/')))
    Address.chop(1);
  return Address;
}

QString ConfigValue(const char *Key) {
  const QString Path = AegisRuntimeDirPath() + QStringLiteral("/Data/Config.json");
  QFile File(Path);
  if (!File.open(QIODevice::ReadOnly))
    return {};
  const QJsonObject Root = QJsonDocument::fromJson(File.readAll()).object();
  const QJsonObject Server = Root.value(QStringLiteral("LicenseServer")).toObject();
  if (Server.isEmpty())
    return {};
  return Server.value(QLatin1String(Key)).toString();
}

QString EnvironmentAddress() {
  wchar_t Buffer[512] = {};
  const DWORD Length = GetEnvironmentVariableW(
      L"AEGISNT_LICENSE_ADDRESS", Buffer, static_cast<DWORD>(std::size(Buffer)));
  if (Length == 0 || Length >= std::size(Buffer))
    return {};
  return NormalizedAddress(QString::fromWCharArray(Buffer, static_cast<int>(Length)));
}

// 解析后的完整地址：override > 环境变量 > 配置 > 默认。
QString ResolveAddress() {
  {
    std::lock_guard<std::mutex> Guard(State().Lock);
    if (!State().Address.isEmpty())
      return State().Address;
  }
  const QString FromEnvironment = EnvironmentAddress();
  if (!FromEnvironment.isEmpty())
    return FromEnvironment;
  const QString FromConfig = NormalizedAddress(ConfigValue("Address"));
  if (!FromConfig.isEmpty())
    return FromConfig;
  return QLatin1String(KDefaultAddress);
}

}  // namespace

void SetAddressOverride(const QString &Address) {
  const QString Normalized = NormalizedAddress(Address);
  std::lock_guard<std::mutex> Guard(State().Lock);
  State().Address = Normalized;
}

QString AddressOverride() {
  std::lock_guard<std::mutex> Guard(State().Lock);
  return State().Address;
}

QString LicenseAddress() { return ResolveAddress(); }

QString ChatHost() {
  const QUrl Url(ResolveAddress());
  if (Url.isValid() && !Url.host().isEmpty())
    return Url.host();
  const QString Configured = ConfigValue("ChatHost").trimmed();
  if (!Configured.isEmpty())
    return Configured;
  return QLatin1String(KDefaultChatHost);
}

quint16 ChatPort() {
  const QString Configured = ConfigValue("ChatPort").trimmed();
  bool Ok = false;
  const uint Value = Configured.toUInt(&Ok);
  if (Ok && Value > 0 && Value <= 65535)
    return static_cast<quint16>(Value);
  return KDefaultChatPort;
}

}  // namespace ZZKEEP0004140000ZZ::ZZKEEP0004140001ZZ
