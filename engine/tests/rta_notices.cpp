// Compile with host/quickmenu.cpp and -Ihost -Iruntime/include.
#include "quickmenu.hpp"
#include <algorithm>
#include <cassert>
#include <string>

int main() {
    quickmenu::Picture panel;
    for (int w : {320,640,1280,1920,3840}) {
        for (int h : {w*9/16,w*3/4,w*9/21}) {
            auto render = [&](const std::string& message,const std::string& next="") {
                quickmenu::Menu::draw_note(w,h,message,panel,next);
                assert(panel.width>0 && panel.height>0);
                assert(panel.x==(w-panel.width)/2 && panel.x>=0);
                assert(panel.y>=0 && panel.y+panel.height==h-h/14);
                assert(panel.rgba.size()==std::size_t(panel.width)*panel.height);
                assert((panel.rgba.front()>>24)==0 && (panel.rgba.back()>>24)==0);
                assert(std::any_of(panel.rgba.begin(),panel.rgba.end(),
                    [](auto pixel){return (pixel>>24)>200;}));
                return panel.height;
            };
            int single=render("Waiting for player to save...");
            assert(render("Character mismatch - rejoin before saving")==single);
            assert(render("Waiting for kill rewards before saving...", "Back to cancel")>single);
            assert(render("Chat: "+std::string(121,'W')+"_")>single);
            auto cursor=panel.rgba;
            render("Chat: "+std::string(121,'W'));
            assert(panel.rgba!=cursor);
            render("Chat: "+std::string(121,' ')+"_");
            render("Chat: {test} | ~_");
        }
    }
    quickmenu::Menu::draw_note(320,80,std::string(4000,'W'),panel);
    assert(panel.y==0 && panel.height==80);
}
