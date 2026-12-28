#include "profile_store.h"
#include <iostream>
#define CHECK(x) do { if(!(x)) {std::cerr<<"FAILED: " #x "\n";return 1;} } while(0)
int main(){
    using namespace jaura;
    std::vector<Visit> history;
    remember_visit(history,{"https://example.test","Normal","now"},false);
    remember_visit(history,{"https://private.test","Private","now"},true);
    CHECK(history.size()==1&&history[0].url=="https://example.test");
    remember_visit(history,{"https://example.test","Updated","now"},false);
    CHECK(history.size()==1&&history[0].title=="Updated");
    for(int i=0;i<600;++i)remember_visit(history,{"https://example.test/"+std::to_string(i),"","now"},false);
    CHECK(history.size()==500);
    DownloadRecord d;d.id=1;d.status="Downloading";
    DownloadRecord p;p.id=2;p.private_mode=true;p.status="Complete";
    CHECK(persist_download(d)&&!persist_download(p));
    CHECK(download_active(d)&&!download_active(p));
    std::vector<DownloadRecord> records{d,p};
    discard_private(records);
    CHECK(records.size()==1&&records[0].id==1);
}
