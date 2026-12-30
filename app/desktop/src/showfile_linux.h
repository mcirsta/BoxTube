#pragma once
class QString;
// Opens the file manager on a file, or on a folder. From the GUI's thread.
void showInFolder(const QString& path);
