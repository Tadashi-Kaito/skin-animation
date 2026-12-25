#include "SkinNameResolver.h"
#include <algorithm>
#include <cctype>
#include <dirent.h>
#include <sys/stat.h>
namespace {
std::string Upper(std::string s) { std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return static_cast<char>(std::toupper(c));}); return s; }
bool IsDirectory(const std::string& p) { struct stat st{}; return stat(p.c_str(),&st)==0 && S_ISDIR(st.st_mode); }
}
void SkinNameResolver::SetRoot(const std::string& root) { m_root=root; }
std::vector<std::string> SkinNameResolver::FindMatchingIFPs(const std::string& modelName) const {
 std::vector<std::string> out; if(m_root.empty()||modelName.empty()||!IsDirectory(m_root)) return out;
 const std::string wanted=Upper(modelName); DIR* d=opendir(m_root.c_str()); if(!d) return out;
 while(dirent* e=readdir(d)) { if(e->d_type!=DT_REG && e->d_type!=DT_UNKNOWN) continue; std::string n=e->d_name; auto dot=n.find_last_of('.'); if(dot==std::string::npos) continue; if(Upper(n.substr(dot))==".IFP" && Upper(n.substr(0,dot))==wanted) out.push_back(m_root+"/"+n); }
 closedir(d); return out;
}
std::string SkinNameResolver::ResolveIFP(const std::string& modelName) const { auto v=FindMatchingIFPs(modelName); return v.empty()?std::string():v.front(); }
