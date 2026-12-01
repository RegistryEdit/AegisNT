#include <QResource>

// 引用资源入口点可以保持 QFluent 的静态 rcc 对象存活。
// 上游 DLL 此前会自动执行此初始化。
static const bool qfluentResourcesReady = [] {
    Q_INIT_RESOURCE(res);
    return true;
}();
