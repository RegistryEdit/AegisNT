#include "ServerEndpoints.h"

namespace AegisNT::ServerEndpoints {

QString LicenseAddress() {
#ifdef AEGISNT_LOCAL_SERVICE_ENDPOINTS
    return QStringLiteral("http://127.0.0.1:8888");
#else
    return QStringLiteral("http://38.246.249.137:8888");
#endif
}

QString ChatHost() {
#ifdef AEGISNT_LOCAL_SERVICE_ENDPOINTS
    return QStringLiteral("127.0.0.1");
#else
    return QStringLiteral("38.246.249.137");
#endif
}

quint16 ChatPort() {
#ifdef AEGISNT_LOCAL_SERVICE_ENDPOINTS
    return 1146;
#else
    return 1145;
#endif
}

}
