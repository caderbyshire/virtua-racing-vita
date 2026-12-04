#include "vita_menu.h"
#include "src/host/game_host.h"
#include "src/games/vr/gameplay.h"
#include "src/machine/model1.h"
#include <psp2/ctrl.h>
#include <psp2/kernel/clib.h>
#include <algorithm>
#include <cstdio>
extern "C" {
#include "../screen.h"
}

namespace {
constexpr char settings_path[] = "ux0:data/virtua-racing/graphics.cfg";
constexpr SDL_Color navy{10,19,39,255}, tile{23,37,63,255}, line{60,77,106,255};
constexpr SDL_Color pale{233,239,252,255}, muted{170,191,223,255}, gold{255,210,63,255};
SDL_Color color(VitaMenu::Ink ink)
{
    switch (ink) {
    case VitaMenu::Ink::muted: return muted;
    case VitaMenu::Ink::yellow: return gold;
    case VitaMenu::Ink::dark: return navy;
    default: return pale;
    }
}
}

void VitaSettings::load()
{
    FILE *f = std::fopen(settings_path,"r");
    if (!f) return;
    char version[8]{};
    int distance,detail;
    if (std::fscanf(f,"%7s %d %d",version,&distance,&detail)==3 &&
        (!strcmp(version,"VRG1") || !strcmp(version,"VRG2")) &&
        (distance>=0 && distance<=(!strcmp(version,"VRG1")?1:2)) && (detail==0 || detail==1)) {
        this->distance=distance; detailed_cars=detail;
        // Older VRG2 profiles include edge smoothing and scanline fields.
        int counter, style, rate, aspect, vol, mus, fx, light, mid, coin;
        if (!strcmp(version,"VRG2") &&
            std::fscanf(f,"%*d%d%d%*d%d%d%d%d%d%d%d%d",&counter,&style,&rate,&aspect,
                        &vol,&mus,&fx,&light,&mid,&coin)==10) {
            show_fps=counter==1; pc_style=style==1;
            fps=rate==30?30:60; shape=std::clamp(aspect,0,2);
            volume=std::clamp(vol,0,100); music=std::clamp(mus,0,100); effects=std::clamp(fx,0,100);
            brightness=std::clamp(light,50,150); gamma=std::clamp(mid,50,200); arcade_coin=std::clamp(coin,0,26);
            int renderer;
            if (std::fscanf(f,"%d",&renderer)==1) renderer3d=std::clamp(renderer,0,2);
#ifdef VR_ENHANCED_GXM
            int enhanced=0;
            enhanced_gxm=std::fscanf(f,"%d",&enhanced)==1 && enhanced==1 && fps==60;
#endif
        }
    }
    std::fclose(f);
}

bool VitaSettings::save() const
{
    constexpr char temp[]="ux0:data/virtua-racing/graphics.tmp";
    FILE *f=std::fopen(temp,"w");
    if (!f) return false;
    bool written=std::fprintf(f,"VRG2 %d %d 0 %d %d 0 %d %d %d %d %d %d %d %d %d\n",
        distance,detailed_cars,show_fps,pc_style,fps,shape,volume,music,effects,
        brightness,gamma,arcade_coin,renderer3d)>0;
#ifdef VR_ENHANCED_GXM
    if (written) written=std::fprintf(f,"%d\n",int(enhanced_gxm))>0;
#endif
    bool closed=std::fclose(f)==0;
    return written && closed && std::rename(temp,settings_path)==0;
}

void VitaSettings::apply(model1 &machine, SDL_AudioStream *audio) const
{
    game::vr::set_extended_draw_distance(machine,distance!=0,distance==2);
    game::vr::set_lod(machine,!detailed_cars);
    machine.set_edge_aa(false);
#ifdef VR_VITA_GXM
    machine.set_gpu3d_on(diagnostic_rendering && renderer3d!=2 && !machine.m_g3.wrong);
#endif
    machine.set_volumes(music/100.0f,effects/100.0f);
    if (audio) SDL_SetAudioStreamGain(audio,volume/100.0f);
    vr_screen_tone(brightness,gamma);
}

bool VitaMenu::load_font(Font &font,const char *path)
{
    FILE *f=std::fopen(path,"rb");
    if (!f) return false;
    font.size=std::fgetc(f);
    if (font.size<1 || font.size>64) { std::fclose(f); return false; }
    const int cell=font.size+4;
    SDL_Surface *atlas=SDL_CreateSurface(16*cell,6*cell,SDL_PIXELFORMAT_RGBA32);
    if (!atlas) { std::fclose(f); return false; }
    SDL_ClearSurface(atlas,1,1,1,0);
    bool ok=true;
    for (unsigned i=0; i<font.glyphs.size() && ok; ++i) {
        uint8_t m[5], pixels[64];
        if (std::fread(m,1,sizeof(m),f)!=sizeof(m) || m[0]>std::min(64,cell-2) || m[1]>cell-2) { ok=false; break; }
        const int x=int(i%16)*cell+1, y=int(i/16)*cell+1;
        font.glyphs[i]={{float(x),float(y),float(m[0]),float(m[1])},m[2]-64,m[3]-64,m[4]};
        for (int row=0;row<m[1];++row) {
            if (std::fread(pixels,1,m[0],f)!=m[0]) { ok=false; break; }
            auto *dest=static_cast<uint8_t*>(atlas->pixels)+(y+row)*atlas->pitch+4*x;
            for (int col=0;col<m[0];++col) dest[4*col+3]=pixels[col];
        }
    }
    std::fclose(f);
    if (ok) font.texture=SDL_CreateTextureFromSurface(renderer,atlas);
    SDL_DestroySurface(atlas);
    if (!font.texture) return false;
    SDL_SetTextureBlendMode(font.texture,SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(font.texture,SDL_SCALEMODE_LINEAR);
    return true;
}

bool VitaMenu::load()
{
    if (backdrop && highlight) return true;
    if (!load_font(body,"app0:menu/body.fnt") || !load_font(title,"app0:menu/title.fnt")) {
        sceClibPrintf("VR menu: could not load packaged fonts\n");
        return false;
    }
    SDL_Surface *bar=SDL_CreateSurface(256,1,SDL_PIXELFORMAT_RGBA32);
    if (!bar) return false;
    auto *rgb=static_cast<uint8_t*>(bar->pixels);
    for (int i=0;i<256;i++) {
        rgb[4*i]=255; rgb[4*i+1]=uint8_t(210-i*64/255); rgb[4*i+2]=uint8_t(63-i*33/255); rgb[4*i+3]=255;
    }
    highlight=SDL_CreateTextureFromSurface(renderer,bar);
    SDL_DestroySurface(bar);
    SDL_Surface *art=SDL_LoadBMP("app0:menu/backdrop.bmp");
    if (!art) {
        sceClibPrintf("VR menu: backdrop unavailable: %s\n",SDL_GetError());
        return false;
    }
    backdrop=SDL_CreateTextureFromSurface(renderer,art);
    SDL_DestroySurface(art);
    return backdrop && highlight;
}

void VitaMenu::close()
{
    for (auto *texture : {body.texture,title.texture,highlight,backdrop})
        if (texture) SDL_DestroyTexture(texture);
    body.texture=title.texture=highlight=backdrop=nullptr;
}

float VitaMenu::label(const Font &font,float x,float baseline,std::string_view value,
                      int size,Ink ink,int max_width,bool draw)
{
    const float scale=float(size)/float(font.size);
    if (draw) {
        const auto c=color(ink);
        SDL_SetTextureColorMod(font.texture,c.r,c.g,c.b);
    }
    float advance=0;
    for (unsigned char ch : value) {
        const auto &g=font.glyphs[ch>=32 && ch<=126 ? ch-32 : '?'-32];
        if (advance+g.advance*scale>max_width) break;
        if (draw && g.source.w && g.source.h) {
            const SDL_FRect dst{x+advance+g.left*scale,baseline-g.top*scale,g.source.w*scale,g.source.h*scale};
            SDL_RenderTexture(renderer,font.texture,&g.source,&dst);
        }
        advance+=g.advance*scale;
    }
    return advance;
}

void VitaMenu::text(int x,int baseline,std::string_view value,int size,Ink ink,int max_width)
{
    label(body,float(x),float(baseline),value,size,ink,max_width,true);
}

void VitaMenu::box(int x,int y,int w,int h,SDL_Color col)
{
    SDL_SetRenderDrawColor(renderer,col.r,col.g,col.b,col.a);
    const SDL_FRect rect{float(x),float(y),float(w),float(h)};
    SDL_RenderFillRect(renderer,&rect);
}

void VitaMenu::panel(int x,int y,int w,int h) { box(x,y,w,h,tile); }

bool VitaMenu::begin(std::string_view heading,bool wide)
{
    if (!load() || !vr_screen_acquire()) return false;
    SDL_SetRenderScale(renderer,1,1);
    SDL_RenderTexture(renderer,backdrop,nullptr,nullptr);
    if (wide) box(24,124,912,347,navy);
    // A pair of speed stripes and the same italic face as the desktop menu.
    for (int i=0;i<2;++i)
        for (int y=0;y<14;++y) box(34+i*10+(13-y)/3,26+y,6,1,gold);
    label(title,62,42,"VIRTUA RACING",25,Ink::white,220,true);
    label(title,32,108,heading,60,Ink::yellow,730,true);
    box(34,125,wide ? 892 : 433,2,gold);
    return true;
}

bool VitaMenu::finish() { return vr_screen_submit(renderer); }

void VitaMenu::row(int y,std::string_view name,bool selected,std::string_view value)
{
    const int x=34,w=433,h=45;
    if (selected) {
        const SDL_FRect dst{float(x),float(y),float(w),float(h)};
        SDL_RenderTexture(renderer,highlight,nullptr,&dst);
    } else box(x,y,w,h,tile);
    const int right=x+w-15;
    const int value_width=int(label(body,0,0,value,25,Ink::white,174,false));
    text(x+(selected ? 22 : 15),y+31,name,29,selected ? Ink::dark : Ink::white,w-46-value_width);
    if (!value.empty()) text(right-value_width,y+30,value,25,selected ? Ink::dark : Ink::yellow,175);
}

void VitaMenu::note(std::string_view value)
{
    int y=421;
    while (!value.empty() && y<=467) {
        size_t end=value.size();
        while (end && label(body,0,0,value.substr(0,end),22,Ink::muted,4096,false)>421) {
            auto space=value.rfind(' ',end-1);
            if (space==std::string_view::npos) { end=std::min<size_t>(end,34); break; }
            end=space;
        }
        if (!end) break;
        text(37,y,value.substr(0,end),22,Ink::muted,430);
        value.remove_prefix(end);
        while (!value.empty() && value.front()==' ') value.remove_prefix(1);
        y+=23;
    }
}

void VitaMenu::footer(std::initializer_list<Binding> bindings)
{
    box(0,482,960,62,navy);
    box(34,482,892,1,line);
    int x=35;
    for (const auto &b : bindings) {
        const int width=int(label(body,0,0,b.key,20,Ink::white,150,false))+16;
        box(x,499,width,28,tile);
        text(x+8,520,b.key,20,Ink::yellow);
        x+=width+7;
        x+=int(label(body,x,521,b.action,22,Ink::white,225,true))+22;
    }
}

VitaMenu::Action VitaMenu::pause(model1 &machine,VitaSettings &settings,game_host &host,
                                 SDL_AudioStream *audio,int &selection,int &country)
{
    enum Page { home, display, picture, quality, colours, sound, game, controls, player, buttons, reference };
    struct Location { Page page; int selected; };
    std::vector<Location> path{{home,selection}};
    menu_page page;
    Action action=Action::resume;
    bool done=false, rebuild=true, dirty=true, save_failed=false;
    auto finish_with=[&](Action result){ action=result; done=true; };
    auto back=[&]{
        if (path.size()==1) finish_with(Action::resume);
        else { path.pop_back(); rebuild=true; }
    };
    auto go=[&](Page next){ path.push_back({next,0}); rebuild=true; };
    auto save=[&]{
        settings.apply(machine,audio);
        save_failed=!settings.save();
        sceClibPrintf("VR settings: distance=%d high_detail=%d volume=%d fps=%d saved=%d\n",
                      settings.distance,settings.detailed_cars,settings.volume,settings.fps,!save_failed);
    };
    auto button=[&](const char *label,const char *help,std::function<void()> on_select) {
        page.items.push_back({label,help,{},{},std::move(on_select)});
    };
    auto submenu=[&](const char *label,const char *help,Page target){
        button(label,help,[&,target]{go(target);});
    };
    auto toggle=[&](const char *label,const char *help,bool &field,const char *off="Off",const char *on="On"){
        page.items.push_back({label,help,[&field,off,on]{return field?on:off;},
            [&field,&save](int){field=!field;save();}});
    };
    auto percent=[&](const char *label,const char *help,int &field,int low,int high,int step){
        page.items.push_back({label,help,[&field]{return std::to_string(field)+"%";},
            [&field,&save,low,high,step](int d){field=std::clamp(field+d*step,low,high);save();}});
    };
    auto aspect_ratio=[&]{
        page.items.push_back({"Aspect ratio","A change of cabinet monitor type takes effect when you resume.",
            [&]{const char *shapes[]={"16:9","4:3","Fit screen"};return shapes[settings.shape];},
            [&](int d){settings.shape=(settings.shape+d+3)%3;save();}});
    };
    unsigned previous=~0u;
    while (!done) {
        if (rebuild) {
            page={}; auto current=path.back().page;
            switch (current) {
            case home:
                page.name="PAUSED";
                button("Resume","Return to the game.",[&]{finish_with(Action::resume);});
                submenu("Display","Picture, quality and colours.",display);
                submenu("Sound","Overall volume, music and effects.",sound);
                submenu("Controls","Driving and menu controls.",controls);
                submenu("Cabinet settings","Car colour, aspect ratio, country and race settings.",game);
                button("Multiplayer","Race on local Wi-Fi or join an internet room.",[&]{finish_with(Action::multiplayer);});
                button("Quit","Save and close the game.",[&]{finish_with(Action::quit);});
                break;
            case display:
                page.name="DISPLAY";
                submenu("Picture","Picture shape, target frame rate and FPS counter.",picture);
                submenu("Quality","Draw distance and levels of detail.",quality);
                submenu("Colours","Brightness and gamma.",colours);
                break;
            case picture:
                page.name="PICTURE";
                aspect_ratio();
#ifdef VR_ENHANCED_GXM
                page.items.push_back({"Display mode","Enhanced GXM uses hardware triangles and targets one picture per refresh.",
                    [&]() -> std::string { return settings.enhanced_gxm ? "Enhanced GXM 60" : settings.fps==30 ? "Locked 30" : "Unlocked"; },
                    [&](int dir) {
                        int mode=settings.enhanced_gxm ? 2 : settings.fps==30 ? 0 : 1;
                        mode=(mode+(dir<0 ? 2 : 1))%3;
                        settings.enhanced_gxm=mode==2;
                        settings.fps=mode==0 ? 30 : 60;
                        save();
                    }});
#else
                page.items.push_back({"Frame rate","60 FPS interpolates motion. 30 FPS uses the original arcade motion.",
                    [&]{return std::to_string(settings.fps)+" FPS";},[&](int){settings.fps=settings.fps==60?30:60;save();}});
#endif
                toggle("Show FPS","Show measured game presentations per second.",settings.show_fps);
                break;
            case quality:
                page.name="QUALITY";
                for(auto item:host.display_quality_menu_items()) {
                    auto change=item.change;
                    item.change=[&,change](int d){
                        change(d);
                        const auto modes=host.shared_display_settings();
                        settings.distance=modes.at("draw_distance")=="nearby"?2:modes.at("draw_distance")=="extended"?1:0;
                        settings.detailed_cars=modes.at("lod")=="off";
                        save();
                    };
                    if(item.label=="Draw distance") item.help="Nearby adds scenery around you. Full draws the whole course and costs more FPS.";
                    if(item.label=="LOD") item.help="On simplifies distant cars. Off keeps high detail within arcade draw distance.";
                    page.items.push_back(std::move(item));
                }
                button("Restore arcade settings","Restore arcade draw distance and car detail.",[&]{
                    settings.distance=0; settings.detailed_cars=false;
                    host.load_settings({{"draw_distance","arcade"},{"lod","on"}});
                    save();});
                break;
            case colours:
                page.name="COLOURS";
                percent("Brightness","100% is the original picture.",settings.brightness,50,150,5);
                percent("Gamma","Adjust the middle tones of the picture.",settings.gamma,50,200,5);
                break;
            case sound:
                page.name="SOUND";
                percent("Volume","Overall game volume.",settings.volume,0,100,10);
                percent("Music","Music volume within overall volume.",settings.music,0,100,10);
                percent("Effects and voices","Hits, voices and the announcer.",settings.effects,0,100,10);
                break;
            case game: {
                page.name="CABINET SETTINGS";
                auto items=host.game_menu_items();
                for(auto &item:items) if(item.label=="Car color") {
                    item.label="Car colour";
                    page.items.push_back(item);
                }
                aspect_ratio();
                page.items.push_back({"Country","Sets the cabinet region and its game text. Changes restart the game on resume.",
                    [&]{const char *names[]={"Japan","U.S.","Export"};return country<0?"Unavailable":names[country];},
                    [&](int d){if(country>=0) country=(country+d+3)%3;}});
                page.items.push_back({"Play style","PC uses free play. Arcade uses the cabinet coin setting. Changing style restarts the game.",
                    [&]{return settings.pc_style?"PC":"Arcade";},[&](int){
                        if(!settings.pc_style) settings.arcade_coin=std::max(0,game::vr::coin_setting(machine));
                        settings.pc_style=!settings.pc_style;
                        game::vr::set_coin_setting(machine,settings.pc_style?game::vr::FREE_PLAY:settings.arcade_coin);
                        save();finish_with(Action::reset);}});
                for(auto &item:items) {
                    if(item.label=="Car colour" || item.label=="Language") continue;
                    if(item.label=="Service menu"){
                        item.help="Arcade tests and settings. D-pad Down moves and Start selects.";
                        item.activate=[&]{finish_with(Action::service);};
                    }
                    page.items.push_back(std::move(item));
                }
                button("Reset game","Restart the arcade cabinet and keep its settings.",[&]{finish_with(Action::reset);});
                break;
            }
            case controls:
                page.name="CONTROLS";
                submenu("Player 1","Steering and pad button assignments.",player);
                submenu("Menu shortcuts","Pause, service and linked-race shortcuts.",reference);
                break;
            case player:
                page.name="PLAYER 1";
                submenu("Pad buttons","Assign the driving controls.",buttons);
                page.items.push_back({"Steering axis","Choose the analog stick for steering.",
                    [&]{return settings.controls.right_stick?"Right stick":"Left stick";},
                    [&](int){settings.controls.right_stick=!settings.controls.right_stick;save_failed=!settings.controls.save();}});
                page.items.push_back({"Pedals","Push the right stick up for throttle or down for brake. Release to coast. Pedal buttons still work.",
                    [&]{return settings.controls.stick_pedals?"Right stick":"Buttons";},
                    [&](int){settings.controls.stick_pedals=!settings.controls.stick_pedals;save_failed=!settings.controls.save();}});
                break;
            case buttons:
                page.name="PAD BUTTONS";
                for(unsigned i=0;i<VitaControls::count;++i)
                    page.items.push_back({VitaControls::labels[i],"Choose a button. An existing assignment swaps with this one.",
                        [&,i]{return VitaControls::names[settings.controls.keys[i]];},
                        [&,i](int d){settings.controls.change(i,d);save_failed=!settings.controls.save();}});
                button("Restore defaults","Restore the standard Vita bindings.",[&]{settings.controls={};save_failed=!settings.controls.save();});
                break;
            case reference: page.name="MENU SHORTCUTS"; break;
            }
            if(current!=home)button("Back","Return to the previous page.",back);
            dirty=true; rebuild=false;
        }
        auto &at=path.back();
        if (dirty) {
            if (!begin(page.name)) return Action::exit;
            if (at.page==reference) {
                const Binding map[]={{"D-pad up","Pause solo game"},{"Select + Triangle","Open room / leave linked race"},
                    {"Select + Square","Hold for linked standings"},{"D-pad Down / Start","Service menu: move / select"},
                    {"Cross / Circle","Select / back"}};
                for(size_t i=0;i<std::size(map);++i){text(37,163+i*32,map[i].key,23,Ink::muted);text(211,163+i*32,map[i].action,23);}
            } else {
                const int count=int(page.items.size()), first=std::clamp(at.selected-3,0,std::max(0,count-5));
                for(int i=first;i<std::min(count,first+5);++i) {
                    const auto &item=page.items[i];
                    row(142+(i-first)*49,item.label,i==at.selected,item.value?item.value():"");
                }
                if(count>5)text(401,117,std::to_string(at.selected+1)+" / "+std::to_string(count),18,Ink::muted);
                note(save_failed?"Applied for this session. Saving to the memory card failed.":page.items[at.selected].help);
            }
            footer({{"D-pad","Choose"},{"Left / Right","Change"},{"Cross","Select"},{"Circle",at.page==home?"Resume":"Back"}});
            if(!this->finish())return Action::exit;
            dirty=false;
        }
        SceCtrlData pad{};sceCtrlPeekBufferPositive(0,&pad,1);
        const unsigned press=pad.buttons & ~previous;previous=pad.buttons;
        if(press&SCE_CTRL_CIRCLE) back();
        else if(press) {
            const int count=int(page.items.size());
            if(press&SCE_CTRL_DOWN)at.selected=(at.selected+1)%count;
            if(press&SCE_CTRL_UP)at.selected=(at.selected+count-1)%count;
            if(at.page==home)selection=at.selected;
            auto &item=page.items[at.selected];
            if(item.change && (press&(SCE_CTRL_LEFT|SCE_CTRL_RIGHT|SCE_CTRL_CROSS)))
                item.change(press&SCE_CTRL_LEFT?-1:1);
            else if(item.activate && (press&SCE_CTRL_CROSS))item.activate();
            dirty=true;
        }
        SDL_Delay(12);
    }
    return action;
}

void VitaMenu::standings(const std::vector<std::string> &lines)
{
    int y=151;
    bool records=false;
    for (const auto &s : lines) {
        if (s.empty()) continue;
        if (s=="Room records") { records=true; y+=5; }
        if (!records && s.size()>10 && s.substr(0,4)!="Room") {
            // The shared cup report uses fixed-width columns for the race table.
            float x=38;
            for (char ch : s) {
                label(body,x,y,std::string_view(&ch,1),21,Ink::white,20,true);
                x+=13;
            }
        } else text(38,y,s,22,records && s=="Room records" ? Ink::yellow : Ink::muted);
        y+=22;
    }
    footer({{"Select + Square","Release to return to race"}});
}
