#pragma once
#include <string>
#include <algorithm>
#include <cctype>
#include "jau_policy.h"

namespace jaura {
inline std::string trim(std::string s) {
    auto ws=[](unsigned char c){return std::isspace(c)!=0;};
    s.erase(s.begin(),std::find_if_not(s.begin(),s.end(),ws));
    s.erase(std::find_if_not(s.rbegin(),s.rend(),ws).base(),s.end());
    return s;
}
inline std::string lower(std::string s) {
    for(char& c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline bool web_url(const std::string& s) {
    auto l=lower(s);
    return l.rfind("https://",0)==0||l.rfind("http://",0)==0;
}
inline std::string encode(const std::string& s) {
    static const char hex[]="0123456789ABCDEF";
    std::string out;
    for(unsigned char c:s) {
        if(jau_fn_url_unreserved(c))out+=static_cast<char>(c);
        else {out+='%';out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}
inline std::string google(const std::string& s) {
    return "https://www.google.com/search?q="+encode(s);
}
struct Destination { enum Kind{Empty,Web,Search,Blocked} kind; std::string value; };
inline Destination resolve(std::string s) {
    s=trim(std::move(s));
    if(s.empty())return {Destination::Empty,{}};
    if(s.size()>8192||s.find_first_of("\r\n\t")!=std::string::npos)return {Destination::Blocked,{}};
    const auto hostEnd=s.find_first_of("/?#");
    const auto host=s.substr(0,hostEnd);
    auto colon=host.find(':');
    bool port=colon!=std::string::npos && colon+1<host.size() &&
        std::all_of(host.begin()+colon+1,host.end(),[](unsigned char c){return std::isdigit(c)!=0;});
    bool address=host.find('.')!=std::string::npos||host=="localhost"||host.rfind("localhost:",0)==0||host.rfind("[",0)==0;
    bool scheme=colon!=std::string::npos && !(address&&port) && host.rfind("[",0)!=0;
    bool spaces=std::any_of(s.begin(),s.end(),[](unsigned char c){return std::isspace(c)!=0;});
    switch(jau_fn_navigation_kind(web_url(s),scheme,spaces,address)) {
        case 0:return {Destination::Empty,{}};
        case 1:return {Destination::Web,s};
        case 2:return {Destination::Web,"https://"+s};
        case 3:return {Destination::Search,s};
        default:return {Destination::Blocked,{}};
    }
}
inline std::string html(const std::string& s) {
    std::string out;
    for(char c:s) {
        switch(c){case '&':out+="&amp;";break;case '<':out+="&lt;";break;case '>':out+="&gt;";break;case '"':out+="&quot;";break;case '\'':out+="&#39;";break;default:out+=c;}
    }
    return out;
}
}
