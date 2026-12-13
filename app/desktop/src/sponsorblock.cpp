#include "sponsorblock.h"
#include <QSettings>
#include <QVariantMap>

namespace {
struct Category { const char* name; const char* label; const char* color; int mode; bool skips; };
// The bar colours are the ones SponsorBlock's users know. Filler is off at first: the database's own advice.
const Category kCategories[] = {
  {"sponsor", QT_TRANSLATE_NOOP("SponsorBlock", "Sponsor"), "#00d400", SponsorBlock::Skip, true},
  {"selfpromo", QT_TRANSLATE_NOOP("SponsorBlock", "Self-promotion"), "#ffff00", SponsorBlock::Skip, true},
  {"interaction", QT_TRANSLATE_NOOP("SponsorBlock", "Reminder to like or subscribe"), "#cc00ff", SponsorBlock::Skip, true},
  {"intro", QT_TRANSLATE_NOOP("SponsorBlock", "Intro, intermission"), "#00ffff", SponsorBlock::Show, true},
  {"outro", QT_TRANSLATE_NOOP("SponsorBlock", "End cards, credits"), "#0202ed", SponsorBlock::Show, true},
  {"preview", QT_TRANSLATE_NOOP("SponsorBlock", "Preview, recap"), "#008fd6", SponsorBlock::Show, true},
  {"hook", QT_TRANSLATE_NOOP("SponsorBlock", "Hook, greeting"), "#395699", SponsorBlock::Show, true},
  {"filler", QT_TRANSLATE_NOOP("SponsorBlock", "Filler, tangent"), "#7300ff", SponsorBlock::Off, true},
  {"music_offtopic", QT_TRANSLATE_NOOP("SponsorBlock", "Non-music part of a music video"), "#ff9900", SponsorBlock::Show, true},
  {"poi_highlight", QT_TRANSLATE_NOOP("SponsorBlock", "Highlight"), "#ff1684", SponsorBlock::Show, false},
  {"exclusive_access", QT_TRANSLATE_NOOP("SponsorBlock", "Exclusive access"), "#008a5c", SponsorBlock::Show, false},
};
const Category* find(const QString& name) {
  for (const Category& c : kCategories) if (name == QLatin1String(c.name)) return &c;
  return nullptr;
}
int stored(const Category& c) { return qBound(0, QSettings().value(QStringLiteral("sponsorblock/") + c.name, c.mode).toInt(), 2); }
}  // namespace

bool SponsorBlock::enabled() const { return QSettings().value("sponsorblock/enabled", false).toBool(); }

void SponsorBlock::setEnabled(bool on) {
  if (on == enabled()) return;
  QSettings().setValue("sponsorblock/enabled", on);
  emit changed();
}

QVariantList SponsorBlock::categories() const {
  QVariantList l;
  for (const Category& c : kCategories)
    l.append(QVariantMap{{"name", c.name}, {"label", tr(c.label)}, {"color", c.color}, {"mode", stored(c)}});
  return l;
}

void SponsorBlock::cycle(const QString& name) {
  const Category* c = find(name);
  if (!c) return;
  const int m = stored(*c);
  QSettings().setValue(QStringLiteral("sponsorblock/") + c->name, c->skips ? (m + 2) % 3 : (m ? Off : Show));
  emit changed();
}

int SponsorBlock::mode(const QString& name) {
  const Category* c = find(name);
  return c && QSettings().value("sponsorblock/enabled", false).toBool() ? stored(*c) : Off;
}

QString SponsorBlock::wanted() {
  QStringList l;
  for (const Category& c : kCategories) if (mode(c.name) != Off) l << c.name;
  return l.join(',');
}

QString SponsorBlock::label(const QString& name) { const Category* c = find(name); return c ? tr(c->label) : name; }
QString SponsorBlock::color(const QString& name) { const Category* c = find(name); return c ? c->color : "#cccccc"; }
