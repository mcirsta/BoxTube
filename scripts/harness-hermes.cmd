set B=%ROOT%\build\hermes\%1
set H=%ROOT%\engines\hermes
set INC=/std:c++20 -DHERMESVM_BOXED_DOUBLES -DHERMESVM_EXCEPTION_ON_OOM -DSTATIC_HERMES -I%H%\API -I%H%\API\jsi -I%H%\public -I%H%\include -I%B%\lib\config
if "%1"=="x64" set INC=%INC% -DHERMESVM_COMPRESSED_POINTERS -DHERMESVM_CONTIGUOUS_HEAP
set NAPI=%B%\API\napi\hermesNapi.lib
set LIBS=/WHOLEARCHIVE:%NAPI% %B%\API\hermes\compileJS.lib %B%\lib\hermesvm_a.lib %B%\lib\VM\hermesVMRuntime.lib %B%\API\hermes\hermesapi.lib %B%\public\hermes\Public\hermesPublic.lib %B%\external\boost\boost_1_86_0\libs\context\boost_context.lib %B%\jsi\jsi.lib winmm.lib advapi32.lib ole32.lib shell32.lib user32.lib
set ADAPTER=%SRC%\adapter_hermes.cpp
