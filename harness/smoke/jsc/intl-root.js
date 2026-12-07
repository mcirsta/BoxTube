// What still works with the minimal (root-locale-only) ICU data of the slim builds.
function t(name, f) { try { print(name + ": " + f()); } catch (e) { print(name + ": THROWS " + e); } }
t("NumberFormat de-DE", () => new Intl.NumberFormat("de-DE").format(1234567.5));
t("NumberFormat en", () => new Intl.NumberFormat("en").format(1234567.5));
t("Number.toLocaleString", () => (1234567.5).toLocaleString());
t("resolved locale", () => new Intl.NumberFormat("de-DE").resolvedOptions().locale);
t("supportedLocalesOf", () => JSON.stringify(Intl.NumberFormat.supportedLocalesOf(["de-DE", "en-US"])));
t("localeCompare", () => ["b", "a", "B", "ä", "z"].sort((x, y) => x.localeCompare(y)).join(""));
t("Collator sv", () => "ä".localeCompare("z", "sv"));
t("Date.toString", () => new Date(Date.UTC(2026, 11, 6, 12)).toString());
t("Date.toLocaleString", () => new Date(Date.UTC(2026, 11, 6, 12)).toLocaleString("en-US", { timeZone: "UTC" }));
t("DateTimeFormat tz Europe/Berlin", () => new Intl.DateTimeFormat("en", { timeZone: "Europe/Berlin", hour: "numeric", timeZoneName: "short" }).format(new Date(Date.UTC(2026, 6, 1, 12))));
t("normalize NFKC", () => "ﬁ".normalize("NFKC") === "fi");
t("normalize NFD", () => "ä".normalize("NFD").length);
t("toLocaleUpperCase tr", () => "i".toLocaleUpperCase("tr"));
t("Segmenter grapheme", () => [...new Intl.Segmenter("en", { granularity: "grapheme" }).segment("áb")].length);
t("Segmenter word", () => [...new Intl.Segmenter("en", { granularity: "word" }).segment("hello big world")].filter(s => s.isWordLike).length);
t("PluralRules en", () => new Intl.PluralRules("en").select(1));
t("RelativeTimeFormat", () => new Intl.RelativeTimeFormat("en").format(-1, "day"));
t("ListFormat", () => new Intl.ListFormat("en").format(["a", "b", "c"]));
t("DisplayNames", () => new Intl.DisplayNames("en", { type: "region" }).of("DE"));
t("regex \p{Script=Greek} / emoji", () => /\p{Script=Greek}/u.test("α") && /\p{Emoji}/u.test("😀"));
t("Intl.Locale", () => new Intl.Locale("de-Latn-DE").maximize().toString());
