#pragma once

#include <QString>

// 运行时基目录与模块路径锚定。
//
// EXE 形态下本模块即 exe 自身，返回值与 ZZKEEP0002970000ZZ::applicationDirPath()
// 一致；DLL 形态(注入 explorer 等宿主进程)下 applicationDirPath() 会指向宿主
// 可执行文件目录(如 C:\Windows)，因此所有安装目录引用必须改用这里的锚定：
// 通过本模块内函数地址反查模块句柄(ZZKEEP0002990000ZZ ZZKEEP0002990001ZZ)得到
// DLL 自身路径，基目录即 DLL 所在目录。
QString AegisRuntimeDirPath();

// 本模块完整路径(EXE 时=exe 路径, DLL 时=DLL 路径)。
QString AegisModuleFilePath();
