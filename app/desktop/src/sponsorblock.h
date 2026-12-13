// SponsorBlock settings: the categories of marked stretches and what to do with each (skip, show, off), for the
// menus' SponsorBlock page and for the player. Saved under "sponsorblock/" in the settings; off until turned on.
#pragma once
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class SponsorBlock : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
  // [{name, label, color, mode}]: mode 2 skip, 1 show, 0 off (the highlight and whole-video labels: show or off)
  Q_PROPERTY(QVariantList categories READ categories NOTIFY changed)
 public:
  enum Mode { Off = 0, Show = 1, Skip = 2 };
  bool enabled() const;
  void setEnabled(bool on);
  QVariantList categories() const;
  Q_INVOKABLE void cycle(const QString& name);   // Skip, Show, Off and round again

  static int mode(const QString& name);          // Off when SponsorBlock is off
  static QString wanted();                       // the categories to ask for, comma-separated; "" when off
  static QString label(const QString& name);
  static QString color(const QString& name);
 signals:
  void changed();
};
