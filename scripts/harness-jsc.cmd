rem JavaScriptCore variant is chosen with JSC_VARIANT (jit | nojit | cloop); default jit. x64 only today.
if "%JSC_VARIANT%"=="" set JSC_VARIANT=jit
set B=%ROOT%\build\jsc\%1-%JSC_VARIANT%
set ICULIB=%ROOT%\tools\icu\x64\lib64
set INC=-DSTATICALLY_LINKED_WITH_JavaScriptCore -DWIN32 -I%B%\JavaScriptCore\Headers -I%B%\JavaScriptCore\PrivateHeaders
set LIBS=/OPT:REF %B%\lib\JavaScriptCore.lib %B%\lib\WTF.lib %B%\lib\bmalloc.lib %ICULIB%\icudt.lib %ICULIB%\icuin.lib %ICULIB%\icuuc.lib "%VCToolsInstallDir%..\..\Llvm\x64\lib\clang\22\lib\windows\clang_rt.builtins-x86_64.lib" DbgHelp.lib shlwapi.lib synchronization.lib winmm.lib ws2_32.lib kernel32.lib user32.lib advapi32.lib ole32.lib shell32.lib
set ADAPTER=%SRC%\adapter_jsc.cpp
set ENGINE=jsc-%JSC_VARIANT%
