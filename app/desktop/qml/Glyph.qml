import QtQuick
import QtQuick.Controls.Basic
import BoxTube

// A line icon from Windows' own icon font (Segoe MDL2 Assets, on Windows 10 and 11); `code` is its character, e.g. ""
// (home). Other systems need another font here.
Label {
    property string code
    text: code
    font.family: "Segoe MDL2 Assets"
    font.pixelSize: 18
    color: Theme.text
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
}
