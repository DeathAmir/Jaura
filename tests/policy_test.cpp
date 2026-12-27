#include "navigation.h"
#include <iostream>
#define CHECK(x) do { if(!(x)) {std::cerr << "FAILED: " #x "\n";return 1;} } while(0)
int main(){
    using namespace jaura;
    CHECK(resolve("example.org").value=="https://example.org");
    CHECK(resolve("https://example.org").kind==Destination::Web);
    CHECK(resolve("a b").kind==Destination::Search);
    CHECK(resolve("javascript:alert(1)").kind==Destination::Blocked);
    CHECK(resolve("file:///C:/Windows").kind==Destination::Blocked);
    CHECK(resolve("localhost:8080").kind==Destination::Web);
    CHECK(resolve("  ").kind==Destination::Empty);
    CHECK(google("a & b")=="https://www.google.com/search?q=a%20%26%20b");
    CHECK(encode("\xC3\xA9")=="%C3%A9");
    CHECK(html("<&\"'")=="&lt;&amp;&quot;&#39;");
    CHECK(jau_fn_open_tab_allowed(9,4)==1);
    CHECK(jau_fn_open_tab_allowed(10,4)==0);
    CHECK(jau_fn_open_tab_allowed(31,8)==1);
    CHECK(jau_fn_open_tab_allowed(32,8)==0);
    CHECK(jau_fn_next_tab(0,3,1)==2);
    CHECK(jau_fn_next_tab(2,3,0)==0);
    CHECK(jau_fn_tab_after_close(3,3)==2);
    std::cout<<"Jaura native Jau policy passed ("<<sizeof(void*)*8<<"-bit)\n";
}
