#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>
#include <utility>

namespace jaura {
struct Visit {
    std::string url,title,when;
};
struct DownloadRecord {
    uint64_t id=0;
    uint32_t cef_id=0;
    bool private_mode=false;
    std::string name,url,path,status,when;
    int percent=-1;
    int64_t received=0,total=0;
};
inline void remember_visit(std::vector<Visit>& visits,Visit visit,bool private_mode) {
    if(private_mode||visit.url.empty())return;
    if(!visits.empty()&&visits.front().url==visit.url)visits.front()=std::move(visit);
    else visits.insert(visits.begin(),std::move(visit));
    if(visits.size()>500)visits.resize(500);
}
inline bool download_active(const DownloadRecord& d) {
    return d.status=="Downloading"||d.status=="Waiting"||d.status=="Paused";
}
inline bool persist_download(const DownloadRecord& d){return !d.private_mode;}
inline void discard_private(std::vector<DownloadRecord>& records) {
    records.erase(std::remove_if(records.begin(),records.end(),[](const DownloadRecord& d){return d.private_mode;}),records.end());
}
}
