// macOS: a log of each run, the stack when the app crashes, and what the video decoder was doing when it froze.
#pragma once
#include <QString>

// Everything the app reports goes to <folder>/BoxTube-<date>-<pid>.log as well (the last ten runs are kept).
void diagnosticsStart(const QString& folder);
void diagnosticsEnd();   // the app closes as it should: a log without this line is of a run that did not
