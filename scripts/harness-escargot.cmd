rem ESCARGOT_VARIANT (e.g. munmap) selects build\escargot\<arch>-<variant>; output is bt-escargot-<variant>-<arch>.exe
set B=%ROOT%\build\escargot\%1
if not "%ESCARGOT_VARIANT%"=="" set B=%ROOT%\build\escargot\%1-%ESCARGOT_VARIANT%
if not "%ESCARGOT_VARIANT%"=="" set ENGINE=escargot-%ESCARGOT_VARIANT%
set INC=/I%ROOT%\engines\escargot\src\api
set LIBS=%B%\escargot.lib %B%\libbf.lib %B%\libsimdutf.lib %B%\third_party\GCutil\gc-lib.lib %B%\third_party\runtime_icu_binder\runtime-icu-binder-static.lib user32.lib
set ADAPTER=%SRC%\adapter_escargot.cpp
