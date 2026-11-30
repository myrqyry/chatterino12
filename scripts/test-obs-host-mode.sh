#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="$(mktemp -d)"
trap 'rm -f "$out/host-mode-test" "$out/host-palette-test" "$out/string-compare-test" "$out/highlight-debug-test" "$out/regex-view-test" "$out/svg-widget-test" "$out/host-style-test" "$out/enum-flags-test" "$out/chat-stream-test"; rmdir "$out"' EXIT
"${CXX:-c++}" -std=c++23 -fPIC -DQT_NO_KEYWORDS \
    -Isrc -Ilib/expected-lite/include $(pkg-config --cflags Qt6Widgets) \
    tests/obs-host/HostModeTest.cpp src/common/EmbeddedHostArgs.cpp \
    src/common/Modes.cpp $(pkg-config --libs Qt6Widgets) -o "$out/host-mode-test"
"$out/host-mode-test" --obs-host-argument
"${CXX:-c++}" -std=c++23 -fPIC -Isrc $(pkg-config --cflags Qt6Widgets) \
    tests/obs-host/HostPaletteTest.cpp $(pkg-config --libs Qt6Widgets) -o "$out/host-palette-test"
QT_QPA_PLATFORM=offscreen "$out/host-palette-test"
echo "Host palette observation checks passed"

"${CXX:-c++}" -std=c++23 -fPIC -Isrc $(pkg-config --cflags Qt6Core) \
    tests/obs-host/StringCompareTest.cpp $(pkg-config --libs Qt6Core) -o "$out/string-compare-test"
"$out/string-compare-test"
echo "Mixed UTF-8 string comparison checks passed"

"${CXX:-c++}" -std=c++23 -fPIC -Isrc $(pkg-config --cflags Qt6Core) \
    tests/obs-host/HighlightDebugTest.cpp $(pkg-config --libs Qt6Core) -o "$out/highlight-debug-test"
"$out/highlight-debug-test"
echo "Highlight debug optional checks passed"
"${CXX:-c++}" -std=c++23 -fPIC -Isrc $(pkg-config --cflags Qt6Core) \
    tests/obs-host/RegexViewTest.cpp $(pkg-config --libs Qt6Core) -o "$out/regex-view-test"
"$out/regex-view-test"
echo "Regex view checks passed"

"${CXX:-c++}" -std=c++23 -fPIC -Isrc $(pkg-config --cflags Qt6Widgets Qt6Svg) \
    tests/obs-host/SvgWidgetTest.cpp src/widgets/helper/SvgWidget.cpp \
    $(pkg-config --libs Qt6Widgets Qt6Svg) -o "$out/svg-widget-test"
QT_QPA_PLATFORM=offscreen "$out/svg-widget-test"
echo "Static SVG rendering checks passed"

"${CXX:-c++}" -std=c++23 -fPIC -Isrc $(pkg-config --cflags Qt6Widgets) \
    tests/obs-host/HostStyleTest.cpp $(pkg-config --libs Qt6Widgets) -o "$out/host-style-test"
QT_QPA_PLATFORM=offscreen "$out/host-style-test"

"${CXX:-c++}" -std=c++23 -fPIC -Isrc -Ilib/magic_enum/include $(pkg-config --cflags Qt6Core) \
    tests/obs-host/EnumFlagsCompatibilityTest.cpp $(pkg-config --libs Qt6Core) -o "$out/enum-flags-test"
"$out/enum-flags-test"

"${CXX:-c++}" -std=c++23 -fPIC -Isrc $(pkg-config --cflags Qt6Network) \
    tests/obs-host/ChatStreamTest.cpp $(pkg-config --libs Qt6Network) -o "$out/chat-stream-test"
"$out/chat-stream-test"
