#ifdef VR_LINK_SOUND_WAIT_TRACE
#include "vita_sound_wait_trace.h"
#endif
#include "linked_play.h"
#if defined(VR_LINK_SOUND_AB) || defined(VR_LINK_SOUND_ORACLE)
#include "vita_link_sound.h"
#endif
#ifdef VR_BOARD_TICK_PROFILE
#include "vita_tick_profile.h"
#endif
#ifdef VR_LAN_FRAME_PROFILE
#include "vita_link_profile.h"
#endif

#include "src/games/vr/gameplay.h"
#include "version.h"
#include "vita_room_menu.h"
#include <psp2/ctrl.h>
#include <psp2/kernel/clib.h>
extern "C" {
#include "../screen.h"
}

using game::vr::machine_setting;

uint32_t arcade_fingerprint(const model1::regions &regions)
{
    // The PC menu includes the ROM regions and upstream build ID in its handshake.
    uint32_t hash = 2166136261u;
    for (const auto *rom : {&regions.maincpu, &regions.copro_tables, &regions.copro_data,
            &regions.polygons, &regions.sndcpu, &regions.pcm1, &regions.pcm2, &regions.ioboard})
        for (uint8_t byte : *rom) hash = (hash ^ byte) * 16777619u;
    for (unsigned char byte : std::string(M1_VERSION " " M1_COMMIT))
        hash = (hash ^ byte) * 16777619u;
    return hash;
}

bool LinkedPlay::prepare(model1 &machine, uint32_t fingerprint, std::span<const uint8_t> packet)
{
    if (packet.size()!=17 || !std::equal(packet.begin(),packet.begin()+4,"M1LS") ||
        model1_link::get32(packet.data()+4)!=fingerprint || packet[12]!=4 ||
        packet[13]>1 || packet[14]>1 || packet[15]>3 || packet[16]>3)
        return session.fail("This room needs matching game data and builds.");
    if (!cabinet.begin(session, model1_link::get32(packet.data()+8), game::vr::retire_lan_snapshot, game::vr::room_config.max_devices, game::vr::link_lead_frames, true))
        return false;
    cup.begin(session.members(true), "ux0:data/virtua-racing/linked-cup.txt");
    game::vr::set_language(machine, packet[13]);
    game::vr::set_machine_setting(machine, machine_setting::race_type, packet[14]);
    game::vr::set_machine_setting(machine, machine_setting::course_select, packet[15]);
    game::vr::set_machine_setting(machine, machine_setting::difficulty, packet[16]);
    game::vr::set_machine_setting(machine, machine_setting::car_color, cabinet.player()-1);
    game::vr::set_coin_setting(machine, game::vr::FREE_PLAY);
    game::vr::set_link_player(machine, cabinet.role());
    cabinet.attach(machine);
#ifdef VR_LINK_SOUND_WAIT_TRACE
    vr_sound_trace_reset();
#endif
#ifdef VR_LINK_SOUND_AB
    vr_link_sound_reset();
#endif
    sceClibPrintf("VR link: starting cabinet %d with %d racers\n",cabinet.player(),cabinet.racers());
    return true;
}

void LinkedPlay::start_room(model1 &machine, uint32_t fingerprint)
{
    const auto members=session.members();
    if (members.size()<2 || !std::all_of(members.begin(),members.end(),
            [](const lan_member &member){ return member.status==1 && !member.gone; })) {
        session.fail("Waiting for at least two ready racers.");
        return;
    }
    std::array<uint8_t,17> packet{};
    std::copy_n("M1LS",4,packet.begin());
    model1_link::put32(packet.data()+4,fingerprint);
    model1_link::put32(packet.data()+8,uint32_t(SDL_GetTicksNS()));
    packet[12]=4;
    packet[13]=game::vr::language_value(machine);
    packet[14]=game::vr::machine_setting_value(machine,machine_setting::race_type);
    packet[15]=game::vr::machine_setting_value(machine,machine_setting::course_select);
    packet[16]=game::vr::machine_setting_value(machine,machine_setting::difficulty);
    session.start(packet);
}

bool LinkedPlay::open_host(const char *name, const char *title, int limit)
{
    auto config = game::vr::room_config;
    config.max_devices = limit;
    session.close();
    session = lan_session(config);
    return session.open(name) && session.host(title);
}

LinkedPlay::Result LinkedPlay::lobby(model1 &machine, VitaMenu &menu, uint32_t fingerprint,
                                    bool test, unsigned test_host, const std::string &notice, std::string address)
{
    VitaRoomMenu options;
    options.load();
    if (test || test_host || !address.empty())
        return run_lobby(machine,menu,fingerprint,test,test_host,notice,address,
                         test ? "VR-QA-VITA" : options.racer.c_str(),nullptr,false);
    std::string message=notice;
    for (;;) {
        auto choice=options.choose(menu,message);
        if (choice==VitaRoomMenu::Choice::exit) return Result::exit;
        if (choice==VitaRoomMenu::Choice::back) return Result::solo;
        auto result=run_lobby(machine,menu,fingerprint,false,0,"","",options.racer.c_str(),
                              options.room.c_str(),choice==VitaRoomMenu::Choice::internet);
        if (result!=Result::solo) return result;
        message.clear();
    }
}

LinkedPlay::Result LinkedPlay::run_lobby(model1 &machine, VitaMenu &menu, uint32_t fingerprint,
                                        bool test, unsigned test_host, const std::string &notice, std::string address,
                                        const char *name, const char *title, bool internet)
{
    session.close();
    session.clear_error();
    const bool directed_test=test && !address.empty();
    const int max_racers=game::vr::room_config.max_devices;
    int host_limit=test_host ? int(test_host) : max_racers;
    bool available=session.open(name);
    bool editing=available && internet;
    if (available) {
        if (test_host) {
            available=open_host(name,title,host_limit);
            if (available) sceClibPrintf("VR link: room listening on UDP %u\n",unsigned(session.port()));
        }
        else if (address.empty()) { if (!internet) session.search(); }
        else {
            editing=!session.join_address(address);
            sceClibPrintf("VR link: direct join accepted locally=%d\n",int(!editing));
        }
    }
    constexpr std::string_view characters="0123456789.:";
    size_t digit=0;
    sceClibPrintf("VR link: lobby open=%d fingerprint=%08x\n",int(available),fingerprint);
    const uint64_t opened=SDL_GetTicks();
    unsigned previous=~0u;
    // Zero selects a discovered room. Negative values select the browser actions.
    int action=0;
    uint32_t selected=0;
    bool navigated=false;
    bool logged_join=false, leave_selected=false;
    std::string hint=notice;
    for (;;) {
        SceCtrlData pad{};
        sceCtrlPeekBufferPositive(0,&pad,1);
        const unsigned pressed=pad.buttons & ~previous;
        previous=pad.buttons;
        if (pressed&SCE_CTRL_CIRCLE) {
            if (editing && !internet) { editing=false; session.clear_error(); session.search(); }
            else { session.close(); return Result::solo; }
        }
        const uint64_t now=SDL_GetTicks();
        if (test && now-opened>90000) return Result::exit;
        session.status(1);
        session.update(now);
        const auto rooms=session.rooms();
        int index=0;
        for (size_t i=0;i<rooms.size();i++) if (rooms[i].room==selected) index=int(i);
        if (!editing && session.role()==LAN_SEARCHING) {
            if (!navigated && !rooms.empty()) action=0;
            if (pressed&(SCE_CTRL_DOWN|SCE_CTRL_UP)) navigated=true;
            int slot=action<0 ? int(rooms.size())-action-1 : index;
            const int total=int(rooms.size())+3;
            if (pressed&SCE_CTRL_DOWN) slot=(slot+1)%total;
            if (pressed&SCE_CTRL_UP) slot=(slot+total-1)%total;
            if (slot<int(rooms.size())) { index=slot; selected=rooms[index].room; action=0; }
            else { action=int(rooms.size())-slot-1; selected=0; }
        }
        if (!editing && session.role()==LAN_SEARCHING && action==-1) {
            if (pressed&SCE_CTRL_LEFT) host_limit=std::max(2,host_limit-1);
            if (pressed&SCE_CTRL_RIGHT) host_limit=std::min(max_racers,host_limit+1);
        }
        const bool in_room_before=session.in_room();
        if (editing) {
            if (pressed&SCE_CTRL_UP) digit=(digit+1)%characters.size();
            if (pressed&SCE_CTRL_DOWN) digit=(digit+characters.size()-1)%characters.size();
            if ((pressed&SCE_CTRL_CROSS) && address.size()<21) address+=characters[digit];
            if ((pressed&SCE_CTRL_LEFT) && !address.empty()) address.pop_back();
            if ((pressed&SCE_CTRL_START) && session.join_address(address.find(':')==address.npos ? address+":19793" : address)) { editing=false; hint.clear(); }
        } else if (available && !session.in_room() && (pressed&SCE_CTRL_SQUARE)) {
            editing=true;
        } else if (available && session.role()==LAN_OFF && !directed_test) {
            hint=session.error();
            if (internet) editing=true; else session.search();
        } else if (available && session.role()==LAN_SEARCHING) {
            if ((pressed&SCE_CTRL_TRIANGLE) || (action==-1 && (pressed&SCE_CTRL_CROSS))) {
                session.clear_error(); available=open_host(name,title,host_limit);
            } else if (action==-2 && (pressed&SCE_CTRL_CROSS)) {
                session.clear_error();session.search();navigated=false;
            } else if (action==-3 && (pressed&SCE_CTRL_CROSS)) editing=true;
            else if (!rooms.empty() && (pressed&SCE_CTRL_CROSS) && !rooms[index].playing) {
                session.clear_error(); session.join(rooms[index]);
            } else if (test && !directed_test) {
                for (const auto &room : rooms) if (!room.playing && !strcmp(room.name,"VR-QA-PC")) {
                    sceClibPrintf("VR link: joining local test host\n");
                    session.join(room); break;
                }
            }
        }
        if (session.in_room() && !logged_join) {
            sceClibPrintf("VR link: in room with %u members\n",unsigned(session.members().size()));
            logged_join=true;
        }
        if(session.in_room() && (pressed&(SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT)))
            leave_selected=!leave_selected;
        const bool select_room_action=session.in_room() && logged_join && (pressed&SCE_CTRL_CROSS) && in_room_before;
        if(select_room_action && (leave_selected || !session.hosting())){session.close();return Result::solo;}
        bool launch=(pressed&SCE_CTRL_START) || select_room_action;
        if (test_host && session.hosting()) {
            const auto peers=session.members();
            launch=peers.size()==test_host && std::all_of(peers.begin()+1,peers.end(),[](const lan_member &member) {
                return member.status==1 && !strncmp(member.name,"VR-QA-PC",8);
            });
        }
        if (session.hosting() && launch) {
            session.clear_error(); start_room(machine,fingerprint);
        }
        std::array<uint8_t,LAN_SETTINGS_MOST> start{};
        size_t bytes=0;
        if (session.started(start,bytes)) {
            if (prepare(machine,fingerprint,std::span(start).first(bytes))) return Result::race;
            hint=session.error();
            session.close();
            available=session.open(name) && (internet || session.search());
            editing=internet;
        }
        const bool in_room=session.in_room();
        const char *heading=editing ? (internet ? "INTERNET" : "DIRECT IP") : in_room ? (session.hosting() ? "YOUR ROOM" : "JOINED ROOM") : "LOCAL WI-FI";
        if (!menu.begin(heading)) return Result::exit;
        const auto &message=session.error().empty() ? hint : session.error();
        if (editing) {
            menu.text(36,167,"Host IPv4 address and port",24,VitaMenu::Ink::muted);
            menu.panel(34,182,433,59);
            menu.text(49,223,address+"_",35,VitaMenu::Ink::white,408);
            menu.text(36,281,"Choose a character",22,VitaMenu::Ink::muted);
            for (size_t i=0;i<characters.size();i++) {
                const int x=35+int(i)*36;
                if (i==digit) menu.panel(x,294,32,36);
                menu.text(x+10,321,characters.substr(i,1),25,i==digit ? VitaMenu::Ink::yellow : VitaMenu::Ink::muted);
            }
            menu.note(message.empty() ? "Enter the room address. For a Race Room on port 19793, the address alone is enough." : message);
            menu.footer({{"Up / Down","Choose"},{"Cross","Add"},{"Left","Delete"},{"Start","Connect"},{"Circle","Back"}});
        } else if (in_room) {
            const auto members=session.members();
            menu.text(35,156,std::to_string(members.size())+(session.hosting() ? " / "+std::to_string(host_limit) : "")+" racers",22,VitaMenu::Ink::muted);
            if (session.hosting()) menu.text(291,156,"UDP  "+std::to_string(session.port()),22,VitaMenu::Ink::yellow);
            if(session.hosting())menu.text(36,187,"Start linked race",25,leave_selected?VitaMenu::Ink::white:VitaMenu::Ink::yellow);
            menu.text(session.hosting()?274:36,187,"Leave room",25,leave_selected || !session.hosting()?VitaMenu::Ink::yellow:VitaMenu::Ink::white);
            for (size_t i=0;i<members.size();i++) {
                const int y=197+int(i)*25;
                if (i%2==0) menu.panel(34,y,433,24);
                menu.text(46,y+21,members[i].name,23,VitaMenu::Ink::white,288);
                menu.text(369,y+20,members[i].status?"Ready":"Waiting",21,VitaMenu::Ink::muted);
            }
            menu.note(message.empty() ? (session.hosting() ? "Start the linked race once everyone is ready." : "Waiting for the host to start the race.") : message);
            if (session.hosting()) menu.footer({{"Start","Launch race"},{"Circle","Leave room"}});
            else menu.footer({{"Circle","Leave room"}});
        } else if (session.role()==LAN_SEARCHING) {
            menu.row(138,"Create room",action==-1,"Up to "+std::to_string(host_limit));
            menu.row(186,"Find rooms",action==-2);
            menu.row(234,"Join by address",action==-3);
            menu.text(36,305,"Local rooms",23,VitaMenu::Ink::muted);
            if (rooms.empty()) menu.text(36,342,"Searching this network...",25);
            const int first=std::max(0,index-1);
            for (int i=first;i<std::min(int(rooms.size()),first+2);i++) {
                const auto &room=rooms[i];
                const int y=312+(i-first)*37;
                if (action==0 && i==index) menu.panel(34,y,433,34);
                auto ink=action==0 && i==index ? VitaMenu::Ink::yellow : VitaMenu::Ink::white;
                menu.text(47,y+25,room.name,25,ink,265);
                menu.text(323,y+24,room.playing ? "Racing" : std::to_string(room.devices)+" racers",22,ink);
            }
            menu.note(message.empty() ? (action==-3 ? "Connect to a host by IPv4 address and UDP port." :
                action==-2 ? "Search for rooms on this local network." : action==-1 ? "Start with two or more racers. Left / Right changes the room limit." : "Choose a room to join its starting grid.") : message);
            if (action==-1) menu.footer({{"Up / Down","Choose"},{"Left / Right","Limit"},{"Cross","Create"},{"Circle","Back"}});
            else menu.footer({{"D-pad","Choose"},{"Cross","Select"},{"Triangle","Host"},{"Square","Direct IP"},{"Circle","Back"}});
        } else {
            menu.text(36,191,available ? "Connecting to the room..." : "Network unavailable",30);
            menu.note(message);
            menu.footer({{"Circle","Back"}});
        }
        if (!menu.finish()) return Result::exit;
        SDL_Delay(12);
    }
}

bool LinkedPlay::advance(model1 &machine)
{
#ifdef VR_LINK_DRIVE_REPORT
    paused_during_step=false;
#endif
#ifdef VR_LAN_FRAME_PROFILE
    const uint64_t net_begin=vr_link_sample ? SDL_GetTicksNS() : 0;
    bool hit_lead=false;
#endif

    for (;;) {
        const auto now=SDL_GetTicks();
        session.update(now);
        if (!cabinet.update(session,now,machine)) return false;
        const bool paused=cabinet.paused();
#ifdef VR_LAN_FRAME_PROFILE
        bool lead=false;
        if (!paused && cabinet.ready_for_frame(machine,&lead)) break;
        hit_lead|=lead;
#else
        if (!paused && cabinet.ready_for_frame(machine)) break;
#endif
#ifdef VR_LAN_FRAME_PROFILE
        const uint64_t wait_begin=vr_link_sample ? SDL_GetTicksNS() : 0;
#endif

#ifdef VR_LINK_DRIVE_REPORT
        if (paused) paused_during_step=true;
#endif
#ifdef VR_LINK_SOUND_CONTINUATION
        if (machine.vita_sound_may_continue()) finish_pending_audio();
#endif
        SceCtrlData pad{};
        sceCtrlPeekBufferPositive(0,&pad,1);
        constexpr unsigned leave=SCE_CTRL_SELECT | SCE_CTRL_TRIANGLE;
        if ((pad.buttons & leave)==leave) return session.fail("Left the race.");
        SDL_Delay(1);
#ifdef VR_LAN_FRAME_PROFILE
        if (vr_link_sample) {
            if (paused) vr_link_sample->paused+=SDL_GetTicksNS()-wait_begin;
            else { vr_link_sample->peer_sleep+=SDL_GetTicksNS()-wait_begin; ++vr_link_sample->peer_waits; }
        }
#endif
    }
#ifdef VR_LAN_FRAME_PROFILE
    const uint64_t board_begin=vr_link_sample ? SDL_GetTicksNS() : 0;
    if (vr_link_sample) {
        vr_link_sample->net+=board_begin-net_begin;
        vr_link_sample->lead_hits+=unsigned(hit_lead);
    }
#endif
#ifdef VR_BOARD_TICK_PROFILE
    vr_tick_begin(machine,true);
    cabinet.run_frame(machine,[this](model1 &m) {
        auto *tick = vr_board_tick;
        const uint64_t before = tick && tick->timed() ? SDL_GetTicksNS() : 0;
        cabinet.exchange(m);
        if (before) tick->exchange_ns = SDL_GetTicksNS()-before;
        if (tick) ++tick->exchanges;
    });
    vr_tick_end(machine);
#else
#if defined(VR_LINK_SOUND_CONTINUATION)
    const unsigned sound_phase=machine.work_ram()[0x1138];
#ifdef VR_LINK_SOUND_CATCHUP_AB
    const bool allow_continuation=vr_link_sound_next(sound_phase);
#else
    const bool allow_continuation=sound_phase==0x10 || sound_phase==0x14;
#endif
    constexpr bool worker=true;
#elif defined(VR_LINK_SOUND_AB) && !defined(VR_LINK_SOUND_ORACLE)
    const bool worker=vr_link_sound_next(machine.work_ram()[0x1138]);
#elif defined(VR_LAN_FRAME_PROFILE)
    constexpr bool worker=false; // Preserve the 00.93 frame-profile control.
#else
    constexpr bool worker=true;
#endif
#ifdef VR_LINK_SOUND_ORACLE
    const unsigned phase=machine.work_ram()[0x1138];
#endif
#ifdef VR_LINK_SOUND_AB
    const uint64_t start=SDL_GetTicksNS();
#endif
#ifdef VR_LINK_SOUND_WAIT_TRACE
    vr_sound_trace_begin(machine.work_ram()[0x1138],machine.frame_number());
#endif
    if (worker) machine.begin_vita_frame_sound(true);
#ifdef VR_LINK_SOUND_CATCHUP_AB
    const bool continued=machine.sound_work().continued;
    const unsigned prior_lines=continued ? machine.vita_sound_worker_lines() : 0;
#endif
    cabinet.run_frame(machine);
#ifdef VR_LINK_SOUND_CONTINUATION
    const bool same_phase=machine.work_ram()[0x1138]==sound_phase;
    machine.seal_linked_sound_frame(allow_continuation && machine.defer_vita_sound_tail && same_phase);
#else
    if (worker) machine.seal_linked_sound_frame();
#endif
#ifdef VR_LINK_SOUND_WAIT_TRACE
    vr_sound_trace_sealed(machine.sound_work().threaded_lines);
#endif
#if defined(VR_LINK_SOUND_CATCHUP_AB)
    vr_link_sound_board(SDL_GetTicksNS()-start,machine.vita_sound_worker_lines()-prior_lines);
    vr_link_sound_continued(continued);
#elif defined(VR_LINK_SOUND_AB)
    vr_link_sound_board(SDL_GetTicksNS()-start,worker ? machine.sound_work().threaded_lines : 0);
#endif
#ifdef VR_LINK_SOUND_ORACLE
    vr_sound_tape_pcm(machine,phase);
#endif
#endif
#ifdef VR_LAN_FRAME_PROFILE
    const uint64_t board_end=vr_link_sample ? SDL_GetTicksNS() : 0;
    if (vr_link_sample) { vr_link_sample->board+=board_end-board_begin; ++vr_link_sample->normal_ticks; }
#endif
    cup.update(machine, cabinet);
#ifdef VR_LAN_FRAME_PROFILE
    if (vr_link_sample) vr_link_sample->cup+=SDL_GetTicksNS()-board_end;
#endif

    return true;
}

bool LinkedPlay::show_scores(VitaMenu &menu) const
{
    if (!menu.begin("CHAMPIONSHIP",true)) return false;
    menu.standings(cup.lines());
    return menu.finish();
}
