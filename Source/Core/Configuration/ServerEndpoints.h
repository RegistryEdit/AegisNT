#pragma once

#include <QString>
#include <QtGlobal>

namespace AegisNT::ServerEndpoints {

// 认证（/Login 等）服务基地址，结尾无斜杠。
// 优先级：ZZKEEP0004070000ZZ > 环境变量 ZZKEEP0004070001ZZ >
//         <运行目录>/Data/Config.json 的 ZZKEEP0004080000ZZ.Address > 编译期默认值。
QString LicenseAddress();

// 运行期覆盖（注入器经 --server 传入，或界面里手动指定）。传空串清除。
void SetAddressOverride(const QString &Address);
QString AddressOverride();

// 聊天服务：主机名跟随认证服务地址所在主机，端口取
// LicenseServer.ChatPort（缺省沿用编译期默认值）。
QString ChatHost();
quint16 ChatPort();

}
