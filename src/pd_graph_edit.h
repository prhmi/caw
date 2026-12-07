#pragma once
#include <algorithm>
#include <regex>
#include <sstream>
#include <string>
#include <vector>
#include "pd_patch_editor.h"

// Conservative editor for flat, conventional PD canvases only. Unsupported
// records refuse editing rather than guessing object indices or rewriting data.
namespace pd_graph_edit {
struct Connection {int from=0,outlet=0,to=0,inlet=0;std::size_t line=0;};
struct Graph {std::vector<std::string> lines,objects;std::vector<std::size_t> objectLines;std::vector<Connection> wires;std::string newline="\n";};
inline bool parse(const std::string& source,Graph& g,std::string& error) {
    g=Graph{};bool root=false,seenConnections=false;
    static const std::regex object(R"pd(^#X[ \t]+(obj|msg|text|floatatom|symbolatom|listbox)[ \t]+[-+]?[0-9]+[ \t]+[-+]?[0-9]+[ \t]+.*;[ \t]*$)pd");
    static const std::regex connect(R"pd(^#X[ \t]+connect[ \t]+([0-9]+)[ \t]+([0-9]+)[ \t]+([0-9]+)[ \t]+([0-9]+)[ \t]*;[ \t]*$)pd");
    std::size_t pos=0;
    while(pos<source.size()) {
        auto end=source.find('\n',pos);if(end==std::string::npos)end=source.size();
        auto raw=source.substr(pos,end-pos);
        bool cr=!raw.empty()&&raw.back()=='\r';
        if(cr){raw.pop_back();g.newline="\r\n";}
        const auto line=g.lines.size();g.lines.push_back(source.substr(pos,(end<source.size()?end+1:end)-pos));
        std::smatch m;
        if(raw.rfind("#N canvas ",0)==0) {
            if(root){error="Nested canvases need the Pure Data app.";return false;}root=true;
        } else if(std::regex_match(raw,m,object)) {
            if(seenConnections){error="Objects after connections need the Pure Data app.";return false;}
            g.objectLines.push_back(line);g.objects.push_back(raw);
        } else if(std::regex_match(raw,m,connect)) {
            seenConnections=true;
            try {g.wires.push_back({std::stoi(m[1]),std::stoi(m[2]),std::stoi(m[3]),std::stoi(m[4]),line});}
            catch(...){error="Connection index is too large.";return false;}
        } else if(raw.rfind("#X coords ",0)==0 || raw.empty()) {
            // Keep canvas display metadata and blank lines untouched.
        } else {
            error="This patch has unsupported records. Edit its graph in Pure Data.";return false;
        }
        pos=end<source.size()?end+1:end;
    }
    if(!root){error="Missing PD canvas.";return false;}
    for(const auto& c:g.wires)
        if(c.from<0||c.to<0||c.from>=(int)g.objects.size()||c.to>=(int)g.objects.size()){
            error="A connection references an unknown object.";return false;
        }
    error.clear();return true;
}
inline std::string join(const Graph& g) {std::string out;for(const auto& l:g.lines)out+=l;return out;}
}
