set B=%ROOT%\build\escargot\%1
set INC=/I%ROOT%\engines\escargot\src\api
set LIBS=%B%\escargot.lib %B%\libbf.lib %B%\libsimdutf.lib %B%\third_party\GCutil\gc-lib.lib %B%\third_party\runtime_icu_binder\runtime-icu-binder-static.lib user32.lib
set ADAPTER=%SRC%\adapter_escargot.cpp
