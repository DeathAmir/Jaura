#include "security.h"
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(0)
#include <cstring>

int main() {
    using jaura::network_error;
    CHECK(network_error(-200).certificate);
    CHECK(network_error(-201).certificate);
    CHECK(network_error(-202).certificate);
    CHECK(network_error(-206).certificate);
    CHECK(network_error(-107).certificate);
    CHECK(!network_error(-105).certificate);
    CHECK(!network_error(-106).certificate);
    CHECK(!network_error(-118).certificate);
    CHECK(std::strstr(network_error(-105).advice, "does not prove"));
    CHECK(std::strcmp(network_error(-201).heading, network_error(-202).heading));
}
