#pragma once
#include <charconv>
#include <string>
#include <string_view>
#include <vector>
#include <cctype>

namespace wire {
using std::string_view;
struct Token { string_view value; int end; };
inline std::vector<Token> tokens;
struct Node {
    int id = -1;
    string_view value() const { return id < 0 ? string_view{} : tokens[id].value; }
    int number(int fallback=0) const {
        auto v=value(); if(v.empty()) return fallback;
        int x; return std::from_chars(v.data(),v.data()+v.size(),x).ec == std::errc{} ? x : fallback;
    }
    bool yes() const { return value()=="true"; }
    Node operator[](string_view key) const {
        if(id>=0) for(int i=id+1;i<tokens[id].end;){
            int v=i+1; if(tokens[i].value==key) return {v};
            i=tokens[v].end;
        }
        return {};
    }
    struct Iterator {
        int i;
        Node operator*() const { return {i}; }
        Iterator& operator++() { i=tokens[i].end; return *this; }
        bool operator!=(Iterator other) const { return i!=other.i; }
    };
    Iterator begin() const { return {id<0?0:id+1}; }
    Iterator end() const { return {id<0?0:tokens[id].end}; }
};
inline Node parse(const std::string& s) {
    tokens.clear(); std::vector<int> open; open.reserve(16);
    for(size_t i=0;i<s.size();) {
        char c=s[i]; if(c==','||c==':'||std::isspace((unsigned char)c)){++i;continue;}
        if(c=='}'||c==']'){ if(!open.empty()){tokens[open.back()].end=int(tokens.size());open.pop_back();} ++i;continue; }
        int k=int(tokens.size()); size_t a=i;
        if(c=='{'||c=='['){tokens.push_back({{},k+1});open.push_back(k);++i;}
        else if(c=='"'){
            ++i; a=i; while(i<s.size() && s[i]!='"'){if(s[i]=='\\' && i+1<s.size())++i;++i;}
            tokens.push_back({string_view(s).substr(a,i-a),k+1}); if(i<s.size())++i;
        }else{
            while(i<s.size() && s[i]!=',' && s[i]!=']' && s[i]!='}' && !std::isspace((unsigned char)s[i]))++i;
            tokens.push_back({string_view(s).substr(a,i-a),k+1});
        }
    }
    return {tokens.empty()?-1:0};
}
}
