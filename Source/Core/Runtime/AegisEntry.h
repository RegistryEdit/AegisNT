#pragma once

// AegisNT 应用主入口（原 main() 函数体，逻辑保持不变）。
// EXE 形态：main() 是薄包装；DLL 形态：由 Source/Core/Runtime/ZZKEEP0003360000ZZ.cpp
// 的引导线程 / 导出函数调用。声明独立成头以便两个入口共享。
int AegisApplicationMain(int Argc, char *Argv[]);
