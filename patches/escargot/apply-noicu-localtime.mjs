// Escargot built without ICU treats local time as UTC (zone offset hard-coded to 0). This gives the non-ICU build
// real offsets from the C runtime (Windows: _get_timezone/_get_dstbias; POSIX: tm_gmtoff). Idempotent.
// Usage: node apply-noicu-localtime.mjs [path/to/DateObject.cpp]
import { readFileSync, writeFileSync } from "node:fs";
const f = process.argv[2] || "C:/proj/BoxTube/engines/escargot/src/runtime/DateObject.cpp";
let s = readFileSync(f, "utf8"); const crlf = s.includes("\r\n"); if (crlf) s = s.split("\r\n").join("\n");
if (s.includes("escargotNoIcuOffsets")) { console.log("already applied"); process.exit(0); }
const must = (c, n) => { if (!c) throw new Error("pattern " + n + " not found (engine source changed?)"); };
const helper = `#if !defined(ENABLE_ICU)
// BoxTube: zone offsets (ms east of UTC) for a UTC instant when there is no ICU calendar.
static void escargotNoIcuOffsets(time64_t utcMs, int32_t& stdOffset, int32_t& dstOffset)
{
    stdOffset = 0;
    dstOffset = 0;
    time_t secs = (time_t)(utcMs / 1000);
    struct tm lt;
#if defined(OS_WINDOWS)
    _tzset();
    long tz = 0;
    _get_timezone(&tz);
    stdOffset = (int32_t)(-tz * 1000);
    if (localtime_s(&lt, &secs) == 0 && lt.tm_isdst > 0) {
        long bias = 0;
        _get_dstbias(&bias);
        dstOffset = (int32_t)(-bias * 1000);
    }
#else
    if (localtime_r(&secs, &lt)) {
        dstOffset = lt.tm_isdst > 0 ? 3600 * 1000 : 0;
        stdOffset = (int32_t)(lt.tm_gmtoff * 1000) - dstOffset;
    }
#endif
}
#endif

`;
const a = "// Make timeinfo which assumes UTC timezone offset to\n// timeinfo which assumes local timezone offset";
must(s.includes(a), 1); s = s.replace(a, () => helper + a);
const b = "#else\n    stdOffset = 0;\n#endif\n    if (!IS_IN_TIME_RANGE(t - stdOffset)) {";
must(s.includes(b), 2); s = s.replace(b, () => "#else\n    escargotNoIcuOffsets(t, stdOffset, dstOffset);\n    dstOffset = 0;\n#endif\n    if (!IS_IN_TIME_RANGE(t - stdOffset)) {");
const c = "#else\n    dstOffset = 0;\n#endif\n    t -= msBetweenYears;";
must(s.includes(c), 3); s = s.replace(c, () => "#else\n    escargotNoIcuOffsets(t - stdOffset, stdOffset, dstOffset);\n#endif\n    t -= msBetweenYears;");
const d = "    stdOffset = ucal_get(cal, UCAL_ZONE_OFFSET, &status);\n    dstOffset = ucal_get(cal, UCAL_DST_OFFSET, &status);\n#endif\n\n    out.isdst";
must(s.includes(d), 4); s = s.replace(d, () => "    stdOffset = ucal_get(cal, UCAL_ZONE_OFFSET, &status);\n    dstOffset = ucal_get(cal, UCAL_DST_OFFSET, &status);\n#else\n    escargotNoIcuOffsets(t, stdOffset, dstOffset);\n#endif\n\n    out.isdst");
writeFileSync(f, crlf ? s.split("\n").join("\r\n") : s);
console.log("applied to " + f);
