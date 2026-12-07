// The connection quality's round trip (src/platform/connection_ping.h, issue
// #226): its bands at their edges and the text beside the stars.
#include "platform/connection_ping.h"

#include <cstdio>
#include <string>

using namespace mscharged::connection_ping;

namespace
{
unsigned checks = 0, failures = 0;
void Check(bool value, const char* what)
{
    ++checks;
    if (!value)
    {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

std::string Text(unsigned ms, bool unit)
{
    unsigned short text[16];
    Format(ms, unit, text);
    std::string out;
    for (const unsigned short* c = text; *c; ++c) out += char(*c);
    return out;
}
} // namespace

int main()
{
    Check(BandOf(0).stars == 4 && BandOf(79).stars == 4, "green under 80 ms");
    Check(BandOf(80).stars == 3 && BandOf(149).stars == 3, "yellow from 80 to 149 ms");
    Check(BandOf(150).stars == 2 && BandOf(249).stars == 2, "orange from 150 to 249 ms");
    Check(BandOf(250).stars == 1 && BandOf(10000).stars == 1, "red from 250 ms");
    Check(BandOf(42).rgb == 0x3DDC5A && BandOf(117).rgb == 0xFFD21F && BandOf(187).rgb == 0xFF8A1F
              && BandOf(310).rgb == 0xF03C32,
          "the bands' colours");
    Check(Text(117, true) == "117 ms", "117 ms");
    Check(Text(0, true) == "0 ms", "0 ms");
    Check(Text(10000, true) == "10000 ms", "the transport's cap");
    Check(Text(42, false) == "42", "the number alone");
    unsigned short small[9];
    Format(4294967295u, true, small);
    Check(small[8] == 0, "a short buffer stays ended");
    std::printf("connection_ping: %u checks, %u failed\n", checks, failures);
    return failures ? 1 : 0;
}
