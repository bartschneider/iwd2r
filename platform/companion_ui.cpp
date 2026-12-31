#include "platform/companion_ui.h"

#include "platform/companion.h"

namespace platform::companion {

namespace {

    // One self-contained page: no external fonts, scripts or game art. The CSS
    // is the approved Peanuts-Native / Eden Duo view system; every --img_* and
    // <img> URL is filled in at runtime by /api/asset slices decoded from the
    // player's own IWD2 install.
    std::string BuildWebApp()
    {
        return std::string() + R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>iwd2r companion</title>
<style>
*{box-sizing:border-box;-webkit-font-smoothing:antialiased}
html,body{margin:0;padding:0;background:#070707;color:#f2e6c8;font-family:"Avenir Next","Helvetica Neue",Arial,sans-serif}
body{overflow-x:hidden}
.serif{font-family:"Palatino Linotype",Palatino,"Book Antiqua",Georgia,serif}
.num{font-variant-numeric:tabular-nums;font-feature-settings:"tnum" 1}
img{-webkit-user-drag:none}
button{font:inherit}

/* ---------- prototype bar / device bezel ---------- */
#protobar{height:56px;display:flex;align-items:center;gap:12px;padding:0 18px;background:linear-gradient(#1b1813,#110f0c);border-bottom:1px solid #3a3222;position:relative;z-index:100}
#protobar .ptitle{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;letter-spacing:.06em;color:#f0dfb4;margin-right:6px;white-space:nowrap}
#protobar .ptitle small{display:block;font-family:"Avenir Next",sans-serif;font-size:15px;letter-spacing:.14em;color:#b09a6e;text-transform:uppercase}
.proto-btn{height:38px;padding:0 14px;border-radius:4px;border:1px solid #6b5a36;background:linear-gradient(#2a2418,#16130d);color:#e2d2a8;font-size:15px;letter-spacing:.06em;text-transform:uppercase;cursor:pointer;white-space:nowrap}
.proto-btn:hover{filter:brightness(1.2)}
.proto-btn.active{border-color:#e2b65c;color:#fff2cf;box-shadow:0 0 12px rgba(226,182,92,.35),inset 0 0 10px rgba(226,182,92,.18)}
.proto-note{font-size:15px;color:#a3916a;margin-left:auto;letter-spacing:.03em;text-align:right;line-height:1.4}

#deviceWrap{padding:12px 0 24px;display:flex;justify-content:center;margin:0 auto}
#device{position:relative;border-radius:16px;background:#080808;box-shadow:0 0 0 9px #14120e,0 0 0 11px #2e2719,0 22px 70px rgba(0,0,0,.85)}
#deviceScaler{width:1920px;height:1080px;transform-origin:top left;border-radius:8px;overflow:hidden}
#liveHost{width:1920px;height:1080px}

#gallery{display:none;padding:16px 18px 48px;grid-template-columns:repeat(2,924px);gap:20px 22px;justify-content:center}
body.gallery #gallery{display:grid}
body.gallery #deviceWrap{display:none}
.gal-card{position:relative;width:924px;height:520px;overflow:hidden;border-radius:6px;background:#000;box-shadow:0 0 0 4px #14120e,0 0 0 6px #2e2719,0 12px 30px #000}
.gal-inner{width:1920px;height:1080px;transform-origin:top left;transform:scale(0.48125)}
.gal-label{position:absolute;top:6px;left:6px;z-index:220;padding:3px 10px;border-radius:2px;background:rgba(8,7,6,.85);border:1px solid rgba(226,182,92,.5);font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:15px;letter-spacing:.14em;color:#ffe6a8}

body.shot{background:#000;overflow:hidden}
body.shot #protobar{display:none}
body.shot #deviceWrap{padding:0;display:block}
body.shot #device{border-radius:0;box-shadow:none;background:#000}
body.shot #deviceScaler{border-radius:0}
.shot-toast{display:none !important}

/* ---------- screen + carved-scrollbar system ---------- */
.screen{position:relative;width:1920px;height:1080px;overflow:hidden;color:#efe3c6;font-size:20px;
  background-color:#0c0b09;
  background-image:linear-gradient(rgba(9,8,6,.55),rgba(8,7,6,.74)),var(--img_slate_well);
  background-size:auto,cover;background-position:center;}
.screen *::-webkit-scrollbar{width:13px;height:13px}
.screen *::-webkit-scrollbar-track{background:linear-gradient(90deg,#0b0a08,#1b1710);border-radius:2px;border:1px solid #55492f;box-shadow:inset 0 0 4px #000}
.screen *::-webkit-scrollbar-thumb{background:linear-gradient(90deg,#b28e4a,#6f5527 55%,#4b3919);border-radius:2px;border:1px solid #d8b25e;box-shadow:inset 0 1px 0 rgba(255,235,180,.35),inset 0 0 2px rgba(0,0,0,.55)}
.screen *::-webkit-scrollbar-corner{background:#0b0a08}
.screen::before{content:"";position:absolute;inset:0;pointer-events:none;z-index:0;
  background:radial-gradient(1300px 680px at 50% 4%,rgba(240,205,130,.10),transparent 64%),radial-gradient(1000px 700px at 100% 100%,rgba(0,0,0,.55),transparent 72%)}

.content{position:absolute;left:16px;right:16px;top:132px;bottom:108px;z-index:5}
.screen.nostrip .content{top:8px;bottom:108px}

/* ---------- carved stone / slate / brass design language ---------- */
.slate{position:relative;background-image:linear-gradient(180deg,rgba(10,9,7,.22),rgba(5,4,3,.52)),var(--img_slate_well);background-size:auto,cover;background-position:center;
  border-radius:3px;border:2px solid #6a5a3d;
  box-shadow:inset 2px 2px 0 rgba(255,230,170,.10),inset -1px -1px 0 rgba(0,0,0,.7),inset 0 3px 14px rgba(0,0,0,.88),0 2px 6px rgba(0,0,0,.6)}
.brass{position:relative}
.brass::after{content:"";position:absolute;inset:3px;border:1px solid rgba(214,178,96,.42);border-radius:1px;pointer-events:none;box-shadow:inset 0 0 0 1px rgba(0,0,0,.4)}
.plaque{position:relative;background-image:linear-gradient(180deg,rgba(14,9,4,.16),rgba(5,3,2,.55)),var(--img_walnut_grain);background-size:100% 100%;background-repeat:no-repeat;
  color:#f8eccf;font-family:"Palatino Linotype",Palatino,"Book Antiqua",Georgia,serif;display:flex;flex-direction:column;justify-content:center;
  text-shadow:0 2px 3px rgba(0,0,0,.95);letter-spacing:.03em;border-radius:3px;border:2px solid #7a6a48;
  box-shadow:inset 0 2px 0 rgba(255,231,176,.32),inset 0 -2px 4px rgba(0,0,0,.85),inset 2px 0 0 rgba(255,231,176,.10),inset -2px 0 2px rgba(0,0,0,.55),0 0 0 1px #2a2315,0 3px 8px rgba(0,0,0,.7);overflow:hidden}
.plaque::after{content:"";position:absolute;inset:4px;border:1px solid rgba(214,178,96,.42);border-radius:1px;pointer-events:none;box-shadow:inset 0 0 0 1px rgba(0,0,0,.35)}
.p-jrnl,.p-wide,.p-left,.p-map{background-image:linear-gradient(180deg,rgba(14,9,4,.16),rgba(5,3,2,.55)),var(--img_walnut_grain)}

.btn{display:inline-flex;align-items:center;justify-content:center;gap:10px;border:0;cursor:pointer;font-family:"Palatino Linotype",Palatino,Georgia,serif;color:#f7ecd0;text-shadow:0 1px 2px #000;letter-spacing:.05em;background-color:transparent;background-size:100% 100%;background-repeat:no-repeat;transition:filter .12s,transform .08s;user-select:none;white-space:nowrap}
.btn:hover{filter:brightness(1.18)}
.btn:active{transform:translateY(1px);filter:brightness(.9)}
.btn-med{height:48px;padding:0 26px;font-size:21px;background-image:var(--img_button_med)}
.btn-med.focus{background-image:var(--img_button_med_focus)}
.btn-lrg{height:60px;padding:0 30px;font-size:24px;background-image:var(--img_button_lrg)}
.btn-lrg.focus{background-image:var(--img_button_lrg_focus)}
.btn-std{height:52px;padding:0 28px;font-size:22px;background-image:var(--img_button_std)}

/* Rectangular beveled stone/brass plaques — no rounded SaaS pills. */
.chip{display:inline-flex;align-items:center;gap:6px;height:28px;padding:0 10px;border-radius:2px;font-size:15px;letter-spacing:.06em;text-transform:uppercase;color:#efe2c2;white-space:nowrap;
  background:linear-gradient(180deg,rgba(52,44,30,.96),rgba(16,14,10,.97));border:1px solid #8a764a;
  box-shadow:inset 0 1px 0 rgba(255,235,180,.24),inset 0 -1px 2px rgba(0,0,0,.72),0 1px 2px rgba(0,0,0,.65)}
.chip.gold{border-color:#d9b25f;color:#ffe9b0;background:linear-gradient(180deg,rgba(84,63,26,.96),rgba(27,20,11,.97));box-shadow:inset 0 1px 0 rgba(255,235,180,.38),inset 0 -1px 2px rgba(0,0,0,.72),0 1px 2px rgba(0,0,0,.65)}
.chip.red{border-color:#b7412d;color:#ffc0ae;background:linear-gradient(180deg,rgba(84,25,15,.96),rgba(24,10,8,.97));box-shadow:inset 0 1px 0 rgba(255,190,160,.28),inset 0 -1px 2px rgba(0,0,0,.72)}
.chip.green{border-color:#4f9a58;color:#b9efbc;background:linear-gradient(180deg,rgba(22,56,28,.96),rgba(9,22,12,.97));box-shadow:inset 0 1px 0 rgba(200,255,200,.22),inset 0 -1px 2px rgba(0,0,0,.72)}
.chip.blue{border-color:#4f86c0;color:#c5e3ff;background:linear-gradient(180deg,rgba(20,42,72,.96),rgba(8,16,28,.97));box-shadow:inset 0 1px 0 rgba(190,225,255,.24),inset 0 -1px 2px rgba(0,0,0,.72)}
.dim{color:#d0c3a6}
.tiny{font-size:15px;letter-spacing:.09em;text-transform:uppercase;color:#d8cbab}
.hr-gold{height:1px;background:linear-gradient(90deg,transparent,rgba(214,178,96,.55),transparent)}

/* ---------- party strip ---------- */
.strip{position:absolute;top:0;left:0;right:0;height:126px;z-index:30;display:flex;align-items:center;gap:6px;padding:2px 14px 0 12px;
  background-image:linear-gradient(rgba(22,20,16,.5),rgba(8,7,6,.74)),var(--img_stone_slab);
  background-size:auto,980px 93px;background-repeat:repeat;
  box-shadow:0 5px 16px rgba(0,0,0,.8),inset 0 -1px 0 rgba(217,178,95,.4);border-bottom:1px solid #4a3f28}
.member{position:relative;flex:1 1 0;max-width:246px;min-width:0;height:116px;display:flex;align-items:center;gap:6px;cursor:pointer;border:1px solid rgba(124,105,70,.5);border-radius:3px;padding:0 6px 0 3px;
  background:linear-gradient(180deg,rgba(40,34,23,.72),rgba(12,11,8,.82));
  box-shadow:inset 0 1px 0 rgba(255,230,170,.14),inset 0 -2px 5px rgba(0,0,0,.7),0 2px 5px rgba(0,0,0,.6);transition:transform .1s,border-color .12s}
.member:hover{transform:translateY(-1px);border-color:rgba(226,182,92,.7)}
.member.active{border-color:#e2b65c;box-shadow:0 0 0 1px #e2b65c,0 0 18px rgba(230,184,92,.5),inset 0 0 14px rgba(230,184,92,.18);background:linear-gradient(180deg,rgba(72,55,25,.62),rgba(18,15,10,.86))}
.m-frame{position:relative;width:66px;height:113px;flex:none;margin-top:-1px}
.m-frame img.mfr{position:absolute;inset:0;width:66px;height:113px;display:block}
.m-portrait{position:absolute;left:6px;top:9px;width:54px;height:81px;object-fit:cover;object-position:50% 0%;border-radius:2px}
.m-hpbar{position:absolute;left:8px;top:99px;width:54px;height:7px;background:#070706;border-radius:1px;overflow:hidden;box-shadow:inset 0 1px 2px #000,0 0 0 1px rgba(160,135,80,.45)}
.m-hpfill{height:100%;background:linear-gradient(#f4c467,#b06a1c);border-radius:1px;box-shadow:0 0 5px rgba(240,170,60,.4)}
.m-info{flex:1;min-width:0;padding-left:2px;display:flex;flex-direction:column;gap:2px}
.m-name{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:19px;font-weight:700;line-height:1.08;color:#f8ebca;text-shadow:0 1px 2px #000;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.member.active .m-name{color:#ffe6a8}
.m-cls{display:flex;align-items:baseline;gap:4px;min-width:0;font-size:15px;letter-spacing:.03em;color:#d8ccae;text-transform:uppercase;white-space:nowrap}
.m-cls-name{flex:1 1 auto;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.m-cls-lvl{flex:0 0 auto;flex-shrink:0;color:#e6d7ae}
.m-hptxt{margin-top:auto;width:100%;text-align:right;font-size:18px;font-weight:700;color:#f2f7e8;letter-spacing:.01em;text-shadow:0 1px 2px #000;font-variant-numeric:tabular-nums}
.m-hptxt small{font-weight:600;color:#d8ccae;font-size:15px}
.m-hpbar2{position:relative;width:100%;height:9px;border-radius:2px;background:#070706;border:1px solid #6a5a3d;overflow:hidden;box-shadow:inset 0 2px 3px rgba(0,0,0,.9),0 1px 0 rgba(255,230,170,.1)}
.m-hpbar2 .m-hpfill{height:100%;display:block}
.m-status{display:flex;gap:4px;align-items:center;height:22px;margin-top:1px}
.stat-bezel{width:22px;height:22px;border-radius:50%;display:inline-flex;align-items:center;justify-content:center;background:radial-gradient(circle at 50% 40%,#2c2519,#0a0806 75%);border:1px solid rgba(200,168,92,.55);box-shadow:inset 0 1px 2px rgba(255,230,170,.16),inset 0 -1px 2px rgba(0,0,0,.8),0 1px 2px rgba(0,0,0,.7);flex:none}
.stat-bezel img{width:17px;height:18px;display:block;filter:drop-shadow(0 1px 1px #000)}
.strip-right{flex:none;margin-left:auto;display:flex;align-items:center;gap:8px}
.strip-plaque{width:436px;height:84px;padding:0 20px;flex:none;position:relative}
.strip-plaque .sp1{font-size:22px;letter-spacing:.09em;line-height:1.05}
.strip-plaque .sp2{font-size:15px;font-family:"Avenir Next",sans-serif;letter-spacing:.1em;color:#ecd9ac;text-transform:uppercase;margin-top:3px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.sp-gem{position:absolute;right:14px;top:50%;transform:translateY(-50%);width:10px;height:10px;border-radius:50%;background:radial-gradient(circle at 35% 30%,#b7f8c8,#3fbf6a 55%,#176a35);border:1px solid #d6b25f;box-shadow:0 0 8px rgba(100,235,150,.75)}

)HTML" + R"HTML(/* ---------- targeting banner (carved stone) ---------- */
.target-banner{position:absolute;top:132px;left:50%;transform:translate(-50%,-16px);z-index:60;height:76px;min-width:900px;max-width:1560px;
  display:flex;align-items:center;gap:14px;padding:0 10px;border-radius:3px;
  background-image:linear-gradient(rgba(24,21,15,.82),rgba(9,8,6,.92)),var(--img_stone_slab);background-size:auto,980px 93px;
  border:2px solid #d9b25f;box-shadow:inset 0 2px 0 rgba(255,235,180,.28),inset 0 -2px 4px rgba(0,0,0,.8),inset 0 0 0 1px #2a2214,0 0 22px rgba(230,184,92,.42),0 10px 28px rgba(0,0,0,.8);
  opacity:0;visibility:hidden;pointer-events:none;transition:opacity .18s,transform .18s,visibility .18s}
.target-banner.show{opacity:1;visibility:visible;pointer-events:auto;transform:translate(-50%,0)}
.tb-ic{width:50px;height:50px;border-radius:2px;border:2px solid #c9a55a;box-shadow:0 0 10px rgba(230,184,92,.5),inset 0 0 0 1px #2a2214;object-fit:cover;flex:none}
.tb-text{display:flex;flex-direction:column;line-height:1.1;min-width:0}
.tb-kicker{font-size:15px;letter-spacing:.15em;color:#e9c36a;text-transform:uppercase}
.tb-name{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:24px;color:#fff1cf;text-shadow:0 2px 3px #000;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;max-width:420px}
.tb-sub{font-size:16px;color:#e0d6be;letter-spacing:.04em}
.tb-aim{flex:1;text-align:center;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:21px;color:#f2e3be;letter-spacing:.02em;white-space:nowrap;padding:0 8px}
.tb-aim .pad{display:inline-flex;align-items:center;justify-content:center;width:30px;height:28px;border-radius:2px;background:linear-gradient(#3a3324,#1b1710);border:1px solid #c9a55a;color:#ffe6a8;font-size:16px;font-weight:700;margin:0 3px;vertical-align:-4px;box-shadow:inset 0 1px 0 rgba(255,235,180,.25)}
.target-banner .btn-med{height:48px;padding:0 22px;flex:none}

/* ---------- bottom dock ---------- */
.dock{position:absolute;left:0;right:0;bottom:0;height:100px;z-index:40;display:grid;grid-template-columns:repeat(7,1fr);align-items:center;gap:10px;padding:14px 28px 8px;
  background-image:var(--img_pill_strip),linear-gradient(rgba(18,16,12,.45),rgba(7,7,6,.75)),var(--img_stone_slab);
  background-repeat:repeat-x,no-repeat,repeat-x;background-size:auto 14px,auto,980px 93px;background-position:top center,center,center;
  box-shadow:0 -7px 20px rgba(0,0,0,.75),inset 0 2px 0 rgba(255,230,170,.14);border-top:1px solid #3a3222}
.dock-btn{height:68px;display:flex;align-items:center;justify-content:center;gap:10px;padding:0 10px;min-width:0;border-radius:3px;
  background:linear-gradient(180deg,rgba(44,37,26,.62),rgba(12,11,8,.72));border:1px solid rgba(150,128,84,.42);
  box-shadow:inset 0 1px 0 rgba(255,235,180,.14),inset 0 -2px 4px rgba(0,0,0,.65),0 2px 4px rgba(0,0,0,.45);cursor:pointer;color:#e0d4b6;transition:all .12s}
.dock-btn:hover{filter:brightness(1.16);border-color:rgba(226,182,92,.75)}
.dock-socket{width:52px;height:52px;flex:none;border-radius:3px;overflow:hidden;display:flex;align-items:center;justify-content:center;
  background:linear-gradient(180deg,#0a0907,#17140f);border:2px solid #6b5b3d;
  box-shadow:inset 2px 2px 0 rgba(255,230,170,.08),inset 0 3px 9px rgba(0,0,0,.95),0 0 0 1px #2a2214,0 1px 3px rgba(0,0,0,.7)}
.dock-socket img{width:100%;height:100%;display:block;object-fit:cover;filter:contrast(1.04) saturate(1.05)}
.dock-label{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:21px;letter-spacing:.04em;text-shadow:0 1px 2px #000;color:#efe2c2}
.dock-btn.active{background:linear-gradient(180deg,rgba(108,80,30,.62),rgba(27,21,11,.82));border-color:#e2b65c;
  box-shadow:0 0 0 1px #2a2214,0 0 16px rgba(226,182,92,.45),inset 0 1px 0 rgba(255,235,180,.36),inset 0 0 14px rgba(226,182,92,.2)}
.dock-btn.active .dock-label{color:#ffdf9a}

/* ---------- generic heads ---------- */
.head-plaque{height:60px;padding:0 28px;flex-direction:row;align-items:center;justify-content:space-between}
.head-plaque .hp-t{font-size:28px;letter-spacing:.04em}
.head-plaque .hp-s{font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif}
.col-head{height:48px;display:flex;align-items:center;justify-content:space-between;padding:0 6px;border-bottom:1px solid rgba(200,168,92,.42);margin-bottom:8px}
.col-head .ct{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:25px;color:#f8eccf;letter-spacing:.04em;text-shadow:0 1px 2px #000}
.col-head .cs{font-size:15px;letter-spacing:.09em;text-transform:uppercase;color:#d8ccae}

/* ---------- MAP ---------- */
.map-grid{display:grid;grid-template-columns:640px 1fr;gap:16px;grid-template-rows:minmax(0,1fr);height:840px}
.map-left{display:flex;flex-direction:column;gap:10px;height:840px;min-width:0}
.map-title{height:84px;padding:0 32px;flex:none}
.map-title .mt1{font-size:34px;line-height:1.02;letter-spacing:.02em}
.map-title .mt2{font-size:15px;letter-spacing:.14em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif;margin-top:3px}
.map-info{height:236px;padding:10px 16px;display:grid;grid-template-columns:1fr 1fr;grid-template-rows:auto auto;gap:8px 14px;flex:none}
.info-k{font-size:15px;letter-spacing:.12em;text-transform:uppercase;color:#d8ccae}
.info-v{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#f8ecce;line-height:1.18;text-shadow:0 1px 2px #000}
.info-v small{font-family:"Avenir Next",sans-serif;font-size:15px;color:#e0d6be;letter-spacing:.03em}
.exp-bar{height:10px;border-radius:2px;background:#070706;border:1px solid #6a5a3d;overflow:hidden;margin-top:5px;width:220px;box-shadow:inset 0 2px 3px #000}
.exp-fill{height:100%;background:linear-gradient(90deg,#3d7ff0,#8fd8ff);box-shadow:0 0 8px rgba(100,180,255,.55)}
.gold-box{width:204px;height:72px;background-image:var(--img_gold_coins);background-size:100% 100%;background-repeat:no-repeat;position:relative;margin-top:2px}
.gold-box .gv{position:absolute;right:18px;top:0;height:100%;display:flex;align-items:center;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:28px;color:#ffe6a8;text-shadow:0 1px 2px #000;letter-spacing:.02em}
.map-cmds{height:234px;display:grid;grid-template-columns:1fr 1fr;gap:10px;flex:none}
.cmd-btn{position:relative;height:112px;border:0;cursor:pointer;background-image:var(--img_button_lrg);background-size:100% 100%;background-repeat:no-repeat;display:flex;align-items:center;gap:12px;padding:0 16px;color:#f4e8ca;text-align:left}
.cmd-btn:hover{filter:brightness(1.18)}
.cmd-btn:active{filter:brightness(.9)}
.cmd-btn img.cic{width:70px;height:70px;border-radius:3px;box-shadow:0 3px 7px #000,0 0 0 1px #2a2214;flex:none;object-fit:cover}
.cmd-txt{display:flex;flex-direction:column;gap:3px;min-width:0}
.cmd-l{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:24px;line-height:1.02;text-shadow:0 1px 2px #000}
.cmd-s{font-size:15px;letter-spacing:.07em;text-transform:uppercase;color:#ecd9ac}
/* Clean sage orb socket used by the Map Pause command */
.sage-orb{position:relative;width:62px;height:78px;flex:none;border-radius:3px;overflow:hidden;display:flex;align-items:center;justify-content:center;background:linear-gradient(180deg,#0b0a08,#1b1710);border:2px solid #8a7444;box-shadow:inset 0 2px 8px #000,inset 0 1px 0 rgba(255,230,170,.25),0 2px 5px #000}
.sage-orb img{width:100%;height:100%;object-fit:cover;object-position:50% 18%;display:block}
.cmd-btn.paused .sage-orb{border-color:#7fd8ff;box-shadow:0 0 12px rgba(110,200,255,.7),inset 0 0 8px rgba(110,200,255,.35)}
.map-quick{flex:1;min-height:0;padding:8px 14px;display:flex;flex-direction:column;gap:5px}
.mq-head{display:flex;align-items:baseline;justify-content:space-between}
.mq-name{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#f8ebca}
.mq-name small{font-family:"Avenir Next",sans-serif;font-size:15px;letter-spacing:.08em;text-transform:uppercase;color:#d8ccae;margin-left:6px}
.mq-slots{display:flex;gap:12px;align-items:flex-start;flex:1;min-height:0}
.map-quick .mq-slots + .mq-head{margin-top:8px}
.qi-row{display:flex;gap:6px;align-items:center;flex:none}
.qs{position:relative;width:150px;height:122px;border:0;cursor:pointer;background:none;display:flex;flex-direction:column;align-items:center;gap:2px;flex:none;padding:0}
.qs-slot{position:relative;width:112px;height:100px;background-image:var(--img_slot_square);background-size:100% 100%;background-repeat:no-repeat;display:flex;align-items:center;justify-content:center;transition:filter .12s}
.qs:hover .qs-slot{filter:brightness(1.18)}
.qs.armed .qs-slot{filter:drop-shadow(0 0 10px rgba(230,184,92,.95)) brightness(1.18)}
.qs-slot img{width:68px;height:68px;object-fit:contain;filter:drop-shadow(0 2px 3px rgba(0,0,0,.8))}
.qs-lbl{font-size:15px;color:#e0d6be;letter-spacing:.02em;text-align:center;white-space:nowrap;max-width:146px;overflow:hidden;text-overflow:ellipsis;text-shadow:0 1px 2px #000}
.qs-cnt{position:absolute;right:12px;bottom:10px;font-size:15px;font-weight:700;color:#fff3d0;background:linear-gradient(#3c2f18,#17120a);border:1px solid #c9a55a;border-radius:2px;padding:0 4px;line-height:19px;box-shadow:inset 0 1px 0 rgba(255,235,180,.25),0 1px 2px #000}
.qi-row{display:flex;gap:6px;align-items:center}
.qi{position:relative;display:flex;align-items:center;gap:6px;height:64px;flex:1;min-width:0;border:1px solid rgba(150,128,84,.55);border-radius:3px;background:linear-gradient(180deg,rgba(32,27,18,.72),rgba(11,10,8,.82));cursor:pointer;padding:0 6px;color:#efe2c2;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:19px;text-align:left;box-shadow:inset 0 1px 0 rgba(255,230,170,.12),inset 0 -2px 4px rgba(0,0,0,.55)}
.qi:hover{border-color:#e2b65c;filter:brightness(1.15)}
.qi.armed{border-color:#e2b65c;box-shadow:0 0 10px rgba(226,182,92,.45),inset 0 1px 0 rgba(255,230,170,.2)}
.qi-slot{width:48px;height:48px;background:var(--img_slot_square) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center;flex:none}
.qi-slot img{width:34px;height:34px;object-fit:contain}
.qi-txt{display:flex;flex-direction:column;min-width:0;line-height:1.12;flex:1}
.qi-txt b{font-weight:400;white-space:normal;line-height:1.05;font-size:19px;padding-right:24px}
.qi-txt small{font-family:"Avenir Next",sans-serif;font-size:15px;color:#d8ccae}
.qi-cnt{position:absolute;right:8px;bottom:5px;font-size:15px;font-weight:700;color:#fff3d0;background:rgba(14,11,8,.92);border:1px solid #c9a55a;border-radius:2px;padding:0 4px}
.feat-row-mq{display:flex;gap:6px;align-items:center}
.feat-pill{flex:1;height:34px;display:flex;align-items:center;justify-content:center;gap:6px;border-radius:2px;border:1px solid #8a764a;background:linear-gradient(180deg,rgba(56,45,26,.9),rgba(18,15,10,.95));color:#f4e7c6;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:17px;box-shadow:inset 0 1px 0 rgba(255,235,180,.22),inset 0 -1px 2px rgba(0,0,0,.7);cursor:pointer;white-space:nowrap}
.feat-pill:hover{border-color:#e2b65c;filter:brightness(1.15)}
.feat-pill span.dotg{width:7px;height:7px;background:#e2b65c;transform:rotate(45deg);box-shadow:0 0 5px rgba(226,182,92,.8)}

.map-frame{position:relative;height:830px;border-style:solid;border-width:48px 109px 49px 121px;border-image:var(--img_frame_map) 8.013% 12.111% 8.18% 13.444% stretch}
.map-view{position:relative;width:100%;height:100%;overflow:hidden;background:#04060a;cursor:default}
.map-canvas{position:absolute;inset:0}
.map-topbar{position:absolute;top:12px;left:12px;right:12px;z-index:8;display:flex;align-items:flex-start;justify-content:space-between;gap:6px;pointer-events:none}
.map-world{position:absolute;inset:0;background-image:var(--img_ar1000_map);background-size:cover;background-position:center;transform-origin:50% 50%;transition:transform .28s ease}
.fog-of-war{position:absolute;inset:0;pointer-events:none;z-index:2;
  background:
   radial-gradient(ellipse 36% 32% at 0% 0%,rgba(2,3,5,.96) 0%,rgba(3,4,7,.86) 42%,rgba(3,4,7,.35) 68%,transparent 80%),
   radial-gradient(ellipse 36% 32% at 100% 0%,rgba(2,3,5,.96) 0%,rgba(3,4,7,.86) 42%,rgba(3,4,7,.35) 68%,transparent 80%),
   radial-gradient(ellipse 38% 34% at 0% 100%,rgba(2,3,5,.96) 0%,rgba(3,4,7,.86) 42%,rgba(3,4,7,.35) 68%,transparent 80%),
)HTML" + R"HTML(   radial-gradient(ellipse 38% 34% at 100% 100%,rgba(2,3,5,.96) 0%,rgba(3,4,7,.86) 42%,rgba(3,4,7,.35) 68%,transparent 80%),
   linear-gradient(90deg,rgba(2,3,5,.45),transparent 10%,transparent 90%,rgba(2,3,5,.45)),
   linear-gradient(180deg,rgba(2,3,5,.45),transparent 10%,transparent 90%,rgba(2,3,5,.45));
  box-shadow:inset 0 0 60px 24px rgba(2,3,5,.72)}
.map-token{position:absolute;width:32px;height:32px;border-radius:50%;border:2px solid #d9b25f;box-shadow:0 3px 8px rgba(0,0,0,.85),0 0 0 1px rgba(0,0,0,.65);object-fit:cover;object-position:50% 10%;transform:translate(-50%,-50%);cursor:pointer;z-index:5}
.map-token.active{width:42px;height:42px;border-color:#ffe08a;box-shadow:0 0 0 2px #e2b65c,0 0 16px rgba(255,215,120,.85);z-index:6}
.map-token:hover{z-index:7;filter:brightness(1.12)}
.map-pin{position:absolute;transform:translate(-50%,-50%);border:0;background:none;cursor:pointer;display:flex;flex-direction:column;align-items:center;gap:1px;padding:0;z-index:4}
.map-pin .pin-img{width:38px;height:38px;border-radius:3px;box-shadow:0 3px 8px rgba(0,0,0,.9),0 0 0 1px rgba(0,0,0,.7);transition:transform .12s;display:block;object-fit:cover}
.map-pin:hover .pin-img{transform:scale(1.14)}
.map-pin.tone-gold .pin-img{border:2px solid #e6bd63;box-shadow:0 0 10px rgba(230,180,90,.55),0 3px 8px rgba(0,0,0,.9)}
.map-pin.tone-blue .pin-img{border:2px solid #8fb8e8;box-shadow:0 0 8px rgba(120,170,235,.45),0 3px 8px rgba(0,0,0,.9)}
.map-pin.tone-green .pin-img{border:2px solid #8ccf7c;box-shadow:0 0 8px rgba(120,200,100,.4),0 3px 8px rgba(0,0,0,.9)}
.map-pin.tone-red .pin-img{border:2px solid #e0654d;box-shadow:0 0 12px rgba(230,80,50,.62),0 3px 8px rgba(0,0,0,.9)}
.map-pin.tone-dark .pin-img{border:2px solid #b9a47a}
.map-pin .pl{font-size:15px;letter-spacing:.02em;color:#fff1d0;background:linear-gradient(rgba(22,18,12,.94),rgba(8,7,6,.94));border:1px solid rgba(200,168,92,.5);border-radius:2px;padding:1px 6px;white-space:nowrap;text-shadow:0 1px 1px #000;box-shadow:0 2px 4px rgba(0,0,0,.6)}
.map-pin.sel .pin-img{transform:scale(1.16);box-shadow:0 0 0 2px #ffe08a,0 0 16px rgba(255,215,120,.95)}
.map-pin.sel .pl{border-color:#e2b65c;color:#ffe9b0}
.map-ctrls{position:static;display:flex;gap:6px;z-index:8;flex:none;pointer-events:auto}
.map-ctrl{height:44px;min-width:48px;padding:0 12px;border-radius:2px;border:1px solid #b0924e;background:linear-gradient(rgba(58,48,30,.94),rgba(18,15,10,.95));color:#ffe8b3;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:24px;cursor:pointer;box-shadow:inset 0 1px 0 rgba(255,235,180,.22),0 3px 8px #000}
.map-ctrl:hover{filter:brightness(1.2)}
.map-ctrl.reset{font-size:16px;letter-spacing:.08em;text-transform:uppercase}
.map-callout{position:absolute;left:14px;bottom:14px;width:500px;padding:10px 14px;display:flex;gap:12px;align-items:center;z-index:9;border-radius:3px;
  background:linear-gradient(rgba(18,15,11,.94),rgba(9,8,6,.96)),var(--img_slate_well);background-size:auto,cover;
  border:2px solid #c9a55a;box-shadow:inset 0 2px 0 rgba(255,235,180,.18),0 8px 22px rgba(0,0,0,.88),inset 0 0 18px rgba(0,0,0,.7)}
.map-callout.hidden{display:none}
.map-callout img.cc-pin{width:44px;height:44px;border-radius:2px;border:2px solid #8a7444;flex:none}
.map-callout .cc-t{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#ffe9b0;line-height:1.1}
.map-callout .cc-d{font-size:20px;color:#e4d9c0;line-height:1.35;margin-top:3px}
.map-callout .cc-k{font-size:15px;letter-spacing:.12em;text-transform:uppercase;color:#e9c36a;margin-bottom:2px}
.cc-body{flex:1;min-width:0;padding-right:22px}
.cc-close{position:absolute;top:6px;right:7px;width:30px;height:30px;border-radius:2px;border:1px solid #b0924e;background:linear-gradient(#3a3020,#15120c);color:#ffe6a8;font-size:20px;line-height:26px;text-align:center;cursor:pointer;padding:0;box-shadow:inset 0 1px 0 rgba(255,235,180,.22),0 2px 4px #000}
.cc-close:hover{border-color:#e2b65c;filter:brightness(1.2)}
.globe-wrap{position:absolute;right:10px;bottom:10px;z-index:9;border:0;background:none;padding:0;cursor:pointer;display:flex;flex-direction:column;align-items:center;filter:drop-shadow(0 6px 12px rgba(0,0,0,.9));transition:transform .15s}
.globe-wrap:hover{transform:scale(1.04)}
.globe-wrap img.globe-housing{width:142px;height:181px;display:block;object-fit:fill}
.globe-plate{margin-top:-4px;padding:3px 14px 2px;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:15px;letter-spacing:.14em;color:#f6e7c2;text-shadow:0 1px 2px #000;background:linear-gradient(180deg,rgba(52,42,26,.97),rgba(16,13,9,.98));border:2px solid #8a7444;border-radius:2px;box-shadow:inset 0 1px 0 rgba(255,235,180,.24),0 2px 5px #000}
.map-chips{position:static;display:flex;gap:6px;z-index:8;min-width:0;pointer-events:auto}

/* ---------- PARTY ---------- */
.party-grid{display:grid;grid-template-columns:700px 560px 1fr;gap:16px;grid-template-rows:minmax(0,1fr);height:840px}
.party-left{display:flex;flex-direction:column;gap:10px;height:840px;min-width:0}
.party-name{height:84px;padding:0 30px;flex-direction:row;align-items:center;justify-content:space-between;flex:none}
.party-name .pn1{font-size:32px;line-height:1}
.party-name .pn2{font-size:15px;letter-spacing:.12em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif}
.party-idrow{display:flex;gap:12px;height:574px;flex:none}
.portrait-well{width:272px;padding:12px;display:flex;flex-direction:column;align-items:center;gap:8px;flex:none}
.portrait-frame{position:relative;width:248px;height:390px;flex:none;padding:8px;border-radius:3px;
  background-image:linear-gradient(rgba(18,16,12,.35),rgba(8,7,5,.55)),var(--img_stone_slab);background-size:auto,980px 93px;
  border:2px solid #7a6a48;
  box-shadow:inset 0 2px 0 rgba(255,231,176,.30),inset 0 -3px 6px rgba(0,0,0,.9),inset 2px 0 0 rgba(255,231,176,.10),inset -2px 0 3px rgba(0,0,0,.7),0 0 0 1px #241e13,0 4px 14px rgba(0,0,0,.8)}
.portrait-frame::after{content:"";position:absolute;inset:6px;border:1px solid rgba(214,178,96,.62);border-radius:2px;pointer-events:none;box-shadow:inset 0 0 0 1px rgba(0,0,0,.55),inset 0 2px 8px rgba(0,0,0,.75)}
.portrait-frame img.bigp{width:100%;height:100%;object-fit:cover;object-position:50% 12%;display:block;border-radius:1px;box-shadow:inset 0 0 14px #000}
.identity{flex:1;display:flex;flex-direction:column;justify-content:space-between;gap:10px;min-width:0}
.pu-effects{width:100%;display:flex;flex-direction:column;gap:3px;padding:6px 8px;border-radius:3px;background:linear-gradient(180deg,rgba(28,24,17,.72),rgba(11,10,8,.82));border:1px solid rgba(150,128,84,.45);box-shadow:inset 0 1px 0 rgba(255,230,170,.10)}
.pu-eff{display:flex;align-items:center;gap:6px;font-size:16px;color:#e4d9c0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.pu-eff::before{content:"◆";color:#e2b65c;font-size:15px}
.id-grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.id-card{padding:9px 12px;border-radius:3px;background:linear-gradient(180deg,rgba(36,30,21,.78),rgba(12,11,8,.86));border:1px solid rgba(150,128,84,.55);min-width:0;box-shadow:inset 0 1px 0 rgba(255,230,170,.12),inset 0 -2px 4px rgba(0,0,0,.55)}
.id-card .ik{font-size:15px;letter-spacing:.12em;text-transform:uppercase;color:#d8ccae}
.id-card .iv{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;color:#f9edcd;line-height:1.15;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.xp-card{padding:10px 14px;border-radius:3px;display:flex;flex-direction:column;gap:5px}
.xp-top{display:flex;justify-content:space-between;align-items:baseline}
.xp-top .xt{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;color:#f8ebca}
.xp-top .xv{font-size:16px;color:#e4d9c0}
.hp-card{padding:10px 14px;border-radius:3px;display:flex;flex-direction:column;gap:6px}
.hp-top{display:flex;justify-content:space-between;align-items:baseline}
.hp-big{font-size:28px;font-weight:700;color:#f6ebd2;letter-spacing:.01em}
.hp-big small{font-size:17px;color:#d8ccae;font-weight:400}
.hp-bar{height:16px;border-radius:2px;background:#070706;border:1px solid #6a5a3d;overflow:hidden;box-shadow:inset 0 2px 4px #000,0 1px 0 rgba(255,230,170,.10)}
.hp-fill{height:100%;border-radius:1px}
.hp-fill.full{background:linear-gradient(#86e28e,#2f7d3f);box-shadow:0 0 9px rgba(110,220,120,.45)}
.hp-fill.wound{background:linear-gradient(#f7cc70,#b06a1c);box-shadow:0 0 9px rgba(240,170,60,.45)}
.hp-fill.crit{background:linear-gradient(#ff7c63,#8e1d12);box-shadow:0 0 9px rgba(230,70,45,.55)}
.xp-fill{height:100%;border-radius:1px;background:linear-gradient(90deg,#b98a2e,#f0cf78);box-shadow:0 0 8px rgba(240,200,110,.4)}
.party-bottom{display:grid;grid-template-columns:repeat(5,1fr);gap:10px;height:162px;flex:none}
.sum-card{display:flex;flex-direction:column;align-items:center;justify-content:center;gap:2px;padding:8px}
.sum-card .sv{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:38px;line-height:1;color:#ffe9b0;text-shadow:0 2px 4px #000}
.sum-card .sk{font-size:15px;letter-spacing:.12em;text-transform:uppercase;color:#e4d7b6}
.sum-card .ss{font-size:15px;color:#d8ccae}

.party-mid{display:flex;flex-direction:column;gap:10px;height:840px;min-width:0}
.ability-head{height:84px;padding:0 24px;flex-direction:row;align-items:center;justify-content:space-between;flex:none}
.ability-head .ct{font-size:26px;letter-spacing:.04em;color:#f8eccf}
.ability-head .cs{font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif}
.stat-grid{display:grid;grid-template-columns:1.25fr .70fr .60fr;gap:8px;flex:none}
.stat-cell{position:relative;height:98px;border:18px solid transparent;border-image:var(--img_stat_cell) 27.06% fill / 18px / 0 stretch;display:flex;align-items:center;justify-content:center;gap:6px;font-family:"Palatino Linotype",Palatino,Georgia,serif;color:#f4e6c1;text-shadow:0 1px 2px #000;min-width:0}
.stat-cell.abil{justify-content:flex-start;padding-left:8px}
.stat-cell .ab-n{font-size:22px;letter-spacing:.07em;color:#f6e8c4}
.stat-cell .ab-s{font-size:15px;letter-spacing:.04em;text-transform:uppercase;color:#e0d6be;display:block}
.stat-cell .ab-v{font-size:34px;line-height:1;color:#ffe9b0}
.stat-cell .ab-m{font-size:18px;color:#bfe8c0}
.combat-card{flex:1;padding:12px 16px;display:flex;flex-direction:column;gap:8px;min-height:0}
.combat-card .col-head{height:34px;margin-bottom:2px;padding:0 2px}
.combat-card .col-head .ct{font-size:22px}
.combat-grid{display:grid;grid-template-columns:1fr 1fr;gap:8px;flex:1}
.combat-item{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:6px 10px;border-radius:3px;background:linear-gradient(180deg,rgba(30,26,18,.72),rgba(11,10,8,.82));border:1px solid rgba(150,128,84,.45);box-shadow:inset 0 1px 0 rgba(255,230,170,.1)}
.combat-item .ck{font-size:15px;letter-spacing:.08em;text-transform:uppercase;color:#d8ccae}
.combat-item .cv{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#f8ebca}

.party-right{display:flex;flex-direction:column;gap:10px;height:840px;min-width:0}
.subtabs{display:flex;gap:8px;height:84px;align-items:center;justify-content:center;padding:0 8px;flex:none;
  background:linear-gradient(180deg,rgba(8,7,5,.78),rgba(22,19,14,.55));border:2px solid #5c4e34;border-radius:3px;
  box-shadow:inset 0 3px 10px rgba(0,0,0,.88),inset 0 -1px 0 rgba(255,230,170,.08)}
.subtab{width:150px;height:62px;border:0;cursor:pointer;background:var(--img_oval_tab_wide) center/100% 100% no-repeat;color:#e0d6be;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;text-shadow:0 1px 2px #000,0 0 4px #000;letter-spacing:.03em;filter:drop-shadow(0 2px 2px rgba(0,0,0,.85));transition:filter .12s;padding:0 12px;white-space:nowrap}
.subtab:hover{filter:brightness(1.2) drop-shadow(0 2px 2px rgba(0,0,0,.85));color:#fff2d2}
)HTML" + R"HTML(.subtab.active{color:#fff6d8;filter:drop-shadow(0 0 1px #ffe6a0) drop-shadow(0 0 1px #e2b65c) drop-shadow(0 0 8px rgba(255,205,95,.95)) brightness(1.22);
  background-image:radial-gradient(ellipse at 50% 48%,rgba(255,224,150,.34),rgba(255,224,150,0) 68%),var(--img_oval_tab_wide)}
.ledger{flex:1;padding:16px 20px;overflow-y:auto;font-size:20px;line-height:1.45;min-height:0}
.ledger h3{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:25px;margin:0 0 7px;color:#ffe9b0;letter-spacing:.03em;font-weight:400}
.led-row{display:flex;justify-content:space-between;gap:14px;padding:5px 2px;border-bottom:1px dashed rgba(200,168,92,.26)}
.led-row .lk{color:#e0d6be}
.led-row .lv{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;color:#f8ebca}
.led-row .lv.eff-hint{font-family:"Avenir Next",sans-serif;font-size:16px;color:#e4d9c0;text-align:right}
.led-row .lv.good{color:#93e899}
.led-row .lv.bad{color:#ff9c82}
.led-total{margin-top:7px;padding:5px 10px;border-radius:2px;background:linear-gradient(180deg,rgba(92,68,28,.42),rgba(24,19,11,.5));border:1px solid rgba(226,182,92,.6);display:flex;justify-content:space-between;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:21px;color:#ffe9b0;box-shadow:inset 0 1px 0 rgba(255,235,180,.2)}
.effect-row{display:flex;align-items:center;gap:12px;padding:8px 4px;border-bottom:1px dashed rgba(200,168,92,.26)}
.effect-row img{width:42px;height:46px;filter:drop-shadow(0 2px 3px #000)}
.effect-row .en{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#f8ebca}
.effect-row .ed{font-size:16px;color:#d8ccae}
.feat-row{display:flex;align-items:flex-start;gap:10px;padding:8px 2px;border-bottom:1px dashed rgba(200,168,92,.26)}
.feat-row .fd{width:9px;height:9px;border-radius:1px;transform:rotate(45deg);background:#d9b25f;margin-top:7px;flex:none;box-shadow:0 0 6px rgba(217,178,95,.6)}
.feat-row .fn{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;color:#f8ebca}
.feat-row .fs{font-size:16px;color:#d8ccae}

/* ---------- GEAR ---------- */
.gear-grid{display:grid;grid-template-columns:500px 640px 1fr;gap:16px;grid-template-rows:minmax(0,1fr);height:840px}
.gear-left{display:flex;flex-direction:column;gap:8px;height:840px;min-width:0}
.gear-plaque{height:68px;flex-direction:row;align-items:center;justify-content:space-between;padding:0 26px;flex:none}
.gear-plaque .gt{font-size:24px}
.gear-plaque .gs{font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif}
.equip-list{flex:1;display:flex;flex-direction:column;gap:5px;overflow-y:auto;padding-right:3px;min-height:0}
.equip-row{display:flex;align-items:center;gap:9px;height:50px;padding:0 7px;cursor:pointer;flex:none;min-width:0;border:1px solid rgba(150,128,84,.5);border-radius:3px;
  background:linear-gradient(180deg,rgba(36,30,21,.78),rgba(12,11,8,.86));box-shadow:inset 0 1px 0 rgba(255,230,170,.12),inset 0 -2px 4px rgba(0,0,0,.55)}
.equip-row:hover{border-color:rgba(226,182,92,.8);filter:brightness(1.08)}
.equip-row.empty{opacity:.72}
.equip-slot{width:42px;height:42px;flex:none;background:var(--img_slot_square) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center;position:relative}
.equip-slot img{width:32px;height:32px;object-fit:contain;filter:drop-shadow(0 2px 2px rgba(0,0,0,.8))}
.slot-name{width:92px;flex:none;font-size:15px;letter-spacing:.06em;text-transform:uppercase;color:#d8ccae}
.item-name{flex:1;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;color:#f6eaca;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;min-width:0}
.rarity-dot{width:8px;height:8px;border-radius:50%;flex:none;box-shadow:0 0 6px currentColor}
.gear-footer{height:112px;padding:9px 12px;display:flex;gap:12px;align-items:center;flex:none}
.enc-wrap{flex:1;display:flex;flex-direction:column;gap:5px;min-width:0}
.enc-bar{height:12px;border-radius:2px;background:#070706;border:1px solid #6a5a3d;overflow:hidden;box-shadow:inset 0 2px 3px #000}
.enc-fill{height:100%;background:linear-gradient(90deg,#b98a2e,#f0cf78)}
.gear-footer .gold-box{width:196px;height:66px;margin:0;flex:none}
.gear-footer .gold-box .gv{font-size:20px;right:12px}

.gear-mid{display:flex;flex-direction:column;gap:8px;height:830px;min-width:0}
.backpack-head{height:68px;flex-direction:row;align-items:center;justify-content:space-between;padding:0 26px;flex:none}
.backpack-head .gt{font-size:24px}
.filter-row{display:flex;gap:6px;height:44px;align-items:center;flex:none;padding:0 2px}
.chip-btn{height:38px;padding:0 14px;border-radius:2px;border:1px solid #7a6844;background:linear-gradient(180deg,rgba(52,44,30,.95),rgba(16,14,10,.97));color:#e0d6be;font-size:16px;letter-spacing:.06em;text-transform:uppercase;cursor:pointer;box-shadow:inset 0 1px 0 rgba(255,235,180,.22),inset 0 -1px 2px rgba(0,0,0,.72),0 1px 2px rgba(0,0,0,.55)}
.chip-btn:hover{filter:brightness(1.2)}
.chip-btn.active{border-color:#e2b65c;color:#fff1cc;background:linear-gradient(180deg,rgba(92,68,28,.95),rgba(26,20,11,.97));box-shadow:0 0 10px rgba(226,182,92,.4),inset 0 1px 0 rgba(255,235,180,.35)}
.backpack-grid{flex:1;display:grid;grid-template-columns:repeat(4,1fr);grid-template-rows:repeat(4,1fr);gap:8px;padding:10px;min-height:0}
.bag-slot{position:relative;border:0;cursor:pointer;background:var(--img_slot_square) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center;padding:0;min-width:0;min-height:0}
.bag-slot:hover{filter:brightness(1.15)}
.bag-slot.empty{cursor:default;filter:brightness(.62)}
.bag-slot.sel{filter:brightness(1.15);box-shadow:0 0 0 2px #e2b65c,0 0 16px rgba(226,182,92,.6),inset 0 0 14px rgba(226,182,92,.25);border-radius:4px}
.bag-slot img{width:100px;height:100px;object-fit:contain;pointer-events:none;filter:drop-shadow(0 4px 5px rgba(0,0,0,.75))}
.bag-stack{position:absolute;right:19px;bottom:16px;font-size:15px;font-weight:700;color:#fff3d0;background:linear-gradient(#3c2f18,#17120a);border:1px solid #c9a55a;border-radius:2px;padding:0 5px;line-height:20px;box-shadow:inset 0 1px 0 rgba(255,235,180,.28),0 1px 3px #000}
.bag-slot .rar{position:absolute;left:19px;top:17px;width:8px;height:8px;border-radius:50%;box-shadow:0 0 6px currentColor}

.gear-right{display:flex;flex-direction:column;gap:8px;height:830px;min-width:0}
.detail-head{height:72px;flex-direction:row;align-items:center;justify-content:space-between;padding:0 26px;flex:none}
.detail-head{height:76px;flex-direction:row;align-items:center;justify-content:space-between;padding:0 26px;flex:none}
.dsec{display:none}
.detail-body{flex:1;padding:14px 18px;display:flex;flex-direction:column;gap:8px;overflow-y:auto;min-height:0}
.detail-top{display:flex;gap:14px;flex:none}
.detail-icon{width:148px;height:148px;flex:none;background:var(--img_slot_square) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center;position:relative;filter:drop-shadow(0 2px 5px rgba(0,0,0,.7))}
.detail-icon img{width:104px;height:104px;object-fit:contain;filter:drop-shadow(0 4px 6px rgba(0,0,0,.8))}
.stat-list{flex:1;display:flex;flex-direction:column;gap:2px;font-size:20px;min-width:0}
.stat-line{display:flex;justify-content:space-between;gap:10px;padding:4px 2px;border-bottom:1px dashed rgba(200,168,92,.26)}
.stat-line .sk{color:#d8ccae;font-size:15px;letter-spacing:.05em;text-transform:uppercase}
.stat-line .sv{font-family:"Palatino Linotype",Palatino,Georgia,serif;color:#f8ebca;font-size:20px}
.compare-box{padding:8px 12px;border:1px solid rgba(150,128,84,.6);background:linear-gradient(180deg,rgba(30,26,18,.72),rgba(11,10,8,.82));border-radius:3px;display:flex;flex-direction:column;gap:4px;font-size:19px;flex:none;box-shadow:inset 0 1px 0 rgba(255,230,170,.1)}
.compare-box .cb-h{font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#d8ccae;margin-bottom:1px}
.cmp-line{display:flex;justify-content:space-between;gap:8px}
.cmp-line .good{color:#93e899}
.cmp-line .bad{color:#ff9c82}
.lore{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-style:italic;color:#e4d9c0;font-size:19px;line-height:1.42;border-left:2px solid #8b713c;padding:2px 0 2px 12px;overflow-y:auto;min-height:36px;flex:none}
.gear-extra{display:flex;flex-direction:column;gap:9px;flex:1;min-height:0}
.gear-extra > div{flex:1;justify-content:center}
.enc-impact{padding:8px 12px;border:1px solid rgba(150,128,84,.55);border-radius:3px;background:linear-gradient(180deg,rgba(32,27,19,.75),rgba(11,10,8,.84));box-shadow:inset 0 1px 0 rgba(255,230,170,.12),inset 0 -2px 4px rgba(0,0,0,.5);display:flex;flex-direction:column;gap:5px}
.enc-impact .ei-h{display:flex;justify-content:space-between;align-items:baseline}
.enc-impact .ei-k{font-size:15px;letter-spacing:.11em;text-transform:uppercase;color:#d8ccae}
.enc-impact .ei-v{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#ffe9b0}
.enc-impact .ei-v b{color:#ffce7a;font-weight:400}
.enc-impact .enc-bar{height:11px}
.enc-impact .enc-fill.heavy{background:linear-gradient(90deg,#d4623c,#ffb26b)}
.prof-check{padding:7px 12px;border:1px solid rgba(150,128,84,.55);border-radius:3px;background:linear-gradient(180deg,rgba(32,27,19,.75),rgba(11,10,8,.84));display:flex;align-items:center;justify-content:space-between;gap:10px;box-shadow:inset 0 1px 0 rgba(255,230,170,.12)}
.prof-check .pc-k{font-size:15px;letter-spacing:.11em;text-transform:uppercase;color:#d8ccae}
.prof-check .pc-v{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;color:#b9efbc;display:flex;align-items:center;gap:7px}
.prof-check .pc-v.no{color:#ffb09e}
.ei-note,.pc-note,.ts-note{font-size:15px;letter-spacing:.02em;color:#d8ccae;line-height:1.3}
.prof-check{flex-direction:column;align-items:stretch;justify-content:center;gap:5px}
.prof-check .pc-row{display:flex;align-items:center;justify-content:space-between;gap:10px}
.ts-col{display:flex;flex-direction:column;gap:5px;flex:1;min-width:0}
.ts-avs{display:flex;gap:8px;align-items:center}
.transfer-strip{padding:7px 12px;border:1px solid rgba(150,128,84,.55);border-radius:3px;background:linear-gradient(180deg,rgba(32,27,19,.75),rgba(11,10,8,.84));display:flex;align-items:center;gap:8px;box-shadow:inset 0 1px 0 rgba(255,230,170,.12)}
.transfer-strip .ts-k{font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#d8ccae;width:116px;flex:none;line-height:1.25}
.transfer-btn{border:0;background:none;padding:0;cursor:pointer;flex:none;line-height:0}
.transfer-av{width:46px;height:46px;border-radius:50%;border:2px solid #9a8148;box-shadow:0 2px 5px #000;object-fit:cover;object-position:50% 10%;cursor:pointer;background:#111;padding:0;flex:none;display:block}
.transfer-btn:hover .transfer-av{border-color:#e2b65c;filter:brightness(1.12)}
.detail-actions{margin-top:auto;display:flex;gap:10px;align-items:center;flex:none;padding-top:2px}
.detail-actions .btn{flex:1;height:58px;min-width:0}

/* ---------- SPELLS ---------- */
.spells-top{height:96px;display:flex;align-items:center;gap:10px;margin-bottom:10px}
.book-tabs{display:flex;gap:6px;flex:none}
.book-tab{width:136px;height:56px;background:var(--img_button_med) center/100% 100% no-repeat;border:0;cursor:pointer;color:#e7d7ae;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;text-shadow:0 1px 2px #000}
.book-tab:hover{filter:brightness(1.15)}
.book-tab.active{background-image:var(--img_button_med_focus);color:#fff3d0}
.caster-toggle{display:flex;gap:6px;flex:none;padding:6px;border-radius:3px;background:linear-gradient(180deg,rgba(8,7,5,.78),rgba(22,19,14,.55));border:2px solid #5c4e34;box-shadow:inset 0 3px 9px rgba(0,0,0,.85)}
.caster-btn{height:46px;padding:0 16px;border-radius:2px;border:1px solid #7a6844;background:linear-gradient(180deg,rgba(52,44,30,.95),rgba(16,14,10,.97));color:#e0d6be;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:19px;cursor:pointer;white-space:nowrap;box-shadow:inset 0 1px 0 rgba(255,235,180,.2),0 1px 2px #000}
.caster-btn:hover{filter:brightness(1.15)}
)HTML" + R"HTML(.caster-btn.active{border-color:#e2b65c;color:#fff3d0;background:linear-gradient(180deg,rgba(96,70,28,.95),rgba(28,21,11,.97));box-shadow:0 0 10px rgba(226,182,92,.45),inset 0 1px 0 rgba(255,235,180,.35)}
.level-pills{flex:1;height:92px;display:flex;align-items:center;gap:6px;padding:4px 10px;border-radius:3px;border:2px solid #5c4e34;
  background-image:linear-gradient(rgba(16,14,10,.78),rgba(9,8,6,.86)),var(--img_pill_strip);background-size:auto,auto 100%;background-repeat:no-repeat,repeat-x;overflow:hidden;box-shadow:inset 0 3px 10px rgba(0,0,0,.85)}
.lvl-cell{position:relative;width:98px;height:84px;flex:none;display:flex;flex-direction:column;align-items:center;justify-content:flex-start;gap:0}
.lvl-cell.active::before{content:"";position:absolute;left:50%;top:1px;width:90px;height:55px;transform:translateX(-50%);border-radius:50%;border:2px solid #ffd977;box-shadow:0 0 12px rgba(255,205,95,.95),inset 0 0 8px rgba(255,205,95,.35);pointer-events:none;z-index:3}
.lvl-pill{position:static;width:86px;height:58px;flex:none;border:0;background-size:100% 100%;background-repeat:no-repeat;border-radius:50%;overflow:hidden;clip-path:ellipse(46% 45% at 50% 50%);cursor:pointer;filter:brightness(1.12) contrast(1.06) saturate(.95);transition:filter .12s,transform .1s}
.lvl-pill:hover{filter:brightness(1.22) contrast(1.08)}
.lvl-pill.active{filter:drop-shadow(0 0 1px #ffe6a0) drop-shadow(0 0 8px rgba(255,205,95,.9)) brightness(1.3) contrast(1.08);transform:none}
.lvl-pill.empty{filter:grayscale(.45) brightness(.85) contrast(1.05)}
.lvl-cnt{position:static;flex:none;display:inline-block;font-size:15px;font-weight:700;color:#fff3d0;background:linear-gradient(#3c2f18,#17120a);border:1px solid #c9a55a;border-radius:2px;padding:0 5px;line-height:17px;box-shadow:0 1px 2px #000;z-index:4}
.lvl-cell.empty .lvl-cnt{display:none}
.spells-grid{display:grid;grid-template-columns:632px 596px 640px;grid-template-rows:minmax(0,1fr);gap:16px;height:calc(100% - 112px)}
.v-spells.armed .spells-grid{height:calc(100% - 190px)}
.v-spells.armed .spells-top{margin-top:78px}
.spells-left{display:flex;flex-direction:column;height:100%;min-width:0}
.ready-grid{display:grid;grid-template-columns:repeat(3,1fr);gap:10px 12px;overflow-y:auto;padding-right:4px;min-height:0;flex:1}
.ready-cell{height:194px;border:0;background:none;cursor:pointer;display:flex;flex-direction:column;align-items:center;gap:2px;padding:0}
.ready-slot{position:relative;width:156px;height:156px;background-size:100% 100%;background-repeat:no-repeat;display:flex;align-items:center;justify-content:center;transition:filter .12s}
.ready-cell:hover .ready-slot{filter:brightness(1.16)}
.ready-cell.sel .ready-slot{filter:brightness(1.2) drop-shadow(0 0 12px rgba(230,184,92,.9))}
.ready-slot img{width:92px;height:92px;border-radius:3px;filter:drop-shadow(0 0 8px rgba(90,150,255,.25))}
.ready-cnt{position:absolute;right:22px;bottom:18px;font-size:15px;font-weight:700;color:#fff3d0;background:linear-gradient(#3c2f18,#17120a);border:1px solid #c9a55a;border-radius:2px;padding:0 5px;line-height:20px;box-shadow:0 1px 2px #000}
.ready-name{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:19px;color:#f4e7c8;text-shadow:0 1px 2px #000;white-space:nowrap;max-width:190px;overflow:hidden;text-overflow:ellipsis}
.ready-empty{padding:20px;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;color:#d8ccae;text-align:center;grid-column:1/-1}

.spells-mid{display:flex;flex-direction:column;height:100%;min-width:0}
.known-list{display:flex;flex-direction:column;gap:6px;overflow-y:auto;padding-right:4px;min-height:0;flex:1}
.known-row{position:relative;height:104px;width:100%;flex:none;border:1px solid rgba(150,128,84,.65);border-radius:3px;cursor:pointer;background:linear-gradient(180deg,rgba(40,34,23,.92),rgba(14,12,9,.96));display:flex;align-items:center;gap:12px;padding:0 14px 0 10px;color:#efe3c6;text-align:left;transition:filter .12s,border-color .12s,box-shadow .12s;box-shadow:inset 0 1px 0 rgba(255,230,170,.14),inset 0 -2px 4px rgba(0,0,0,.6),0 2px 4px rgba(0,0,0,.45)}
.known-row:hover{filter:brightness(1.12)}
.known-row.sel{border-color:#ffd777;background:linear-gradient(180deg,rgba(96,72,28,.78),rgba(28,21,11,.94));box-shadow:0 0 0 2px #e2b65c,0 0 18px rgba(255,205,95,.75),inset 0 0 14px rgba(226,182,92,.22);filter:brightness(1.18)}
.known-row.armed{border-color:#ffe9a8;box-shadow:0 0 0 2px #ffd777,0 0 22px rgba(255,200,90,.95),inset 0 0 14px rgba(255,205,95,.25);filter:brightness(1.2)}
.known-ic{width:68px;height:68px;flex:none;border-radius:3px;box-shadow:0 2px 6px #000;margin-left:6px;object-fit:cover}
.known-txt{flex:1;min-width:0;display:flex;flex-direction:column;gap:2px}
.known-name{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:23px;color:#fff1cf;text-shadow:0 1px 2px #000;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.known-meta{font-size:16px;color:#e0d6be;letter-spacing:.03em;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.known-tags{display:flex;flex-direction:column;gap:6px;align-items:flex-end;flex:none;padding-right:8px}

.spells-right{display:flex;flex-direction:column;height:100%;min-width:0}
.detail-head.spell-head{height:76px}
.spell-body{flex:1;padding:14px 18px;display:flex;flex-direction:column;gap:10px;min-height:0;overflow-y:auto}
.spell-top{display:flex;gap:14px;flex:none}
.spell-icon-slot{width:158px;height:158px;flex:none;background:var(--img_slot_circle) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center}
.spell-icon-slot img{width:112px;height:112px;border-radius:4px;box-shadow:0 0 14px rgba(90,150,255,.3)}
.spell-facts{flex:1;display:grid;grid-template-columns:1fr 1fr;gap:6px;min-width:0}
.fact{padding:5px 9px;border-radius:2px;background:linear-gradient(180deg,rgba(30,26,18,.72),rgba(11,10,8,.82));border:1px solid rgba(150,128,84,.45);min-width:0;box-shadow:inset 0 1px 0 rgba(255,230,170,.1)}
.fact .fk{font-size:15px;letter-spacing:.11em;text-transform:uppercase;color:#d8ccae}
.fact .fv{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:19px;color:#f8ebca;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.spell-desc{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;line-height:1.5;color:#efe3c6;overflow-y:auto;min-height:0;flex:1;padding-right:4px;white-space:pre-line}
.spell-actions{margin-top:auto;display:flex;flex-direction:column;gap:6px;flex:none}
.spell-actions .btn-lrg{width:100%}
.spell-hint{font-size:15px;letter-spacing:.04em;color:#d8ccae;text-align:center}

/* ---------- TACTICS ---------- */
.tactics-grid{display:grid;grid-template-columns:786px 1fr;gap:16px;grid-template-rows:minmax(0,1fr);height:830px}
.tac-left{display:flex;flex-direction:column;gap:8px;height:830px;min-width:0}
.tac-head{height:56px;flex:none;padding:0 26px;flex-direction:row;align-items:center;justify-content:space-between}
.tac-head .tt{font-size:26px;letter-spacing:.03em;color:#f8ecce}
.tac-head .ts{font-size:15px;letter-spacing:.11em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif}
.enemy-list{display:flex;flex-direction:column;gap:8px;flex:none}
.enemy-card{display:flex;align-items:center;gap:14px;height:134px;padding:0 14px;border-radius:3px;cursor:pointer;
  background:linear-gradient(90deg,rgba(58,20,14,.86),rgba(20,14,12,.88));border:1px solid rgba(196,74,52,.72);
  box-shadow:inset 0 1px 0 rgba(255,190,160,.16),inset 0 0 16px rgba(170,40,20,.3),0 2px 6px #000}
.enemy-card:hover{filter:brightness(1.12)}
.enemy-card.sel{border-color:#ff8a6a;box-shadow:0 0 0 1px #ff8a6a,0 0 16px rgba(220,90,60,.5),inset 0 0 18px rgba(190,50,25,.35)}
.enemy-crest{width:88px;height:88px;flex:none;background:var(--img_slot_square) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center;position:relative;filter:drop-shadow(0 3px 5px rgba(0,0,0,.7))}
.enemy-crest::after{content:"";position:absolute;inset:12px;border-radius:2px;background:radial-gradient(circle at 50% 45%,rgba(255,120,70,.26),rgba(90,14,8,.42) 80%);border:1px solid rgba(220,90,60,.45);pointer-events:none}
.enemy-crest img{width:54px;height:54px;object-fit:contain;position:relative;z-index:1;filter:drop-shadow(0 2px 3px rgba(0,0,0,.9)) saturate(1.15) contrast(1.05)}
.enemy-main{flex:1;min-width:0;display:flex;flex-direction:column;gap:4px}
.enemy-name{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#ffe6d6;line-height:1.05;text-shadow:0 1px 2px #000}
.enemy-sub{font-size:16px;color:#e6c3b6;letter-spacing:.04em}
.enemy-hpbar{height:12px;border-radius:2px;background:#0a0706;border:1px solid rgba(196,74,52,.55);overflow:hidden;box-shadow:inset 0 2px 3px #000}
.enemy-hpfill{height:100%;background:linear-gradient(90deg,#ff7b5c,#b22f1c);box-shadow:0 0 8px rgba(255,90,60,.55)}
.enemy-state{font-size:16px;letter-spacing:.04em;color:#ffc0ad}
.enemy-side{display:flex;flex-direction:column;align-items:flex-end;gap:3px;flex:none;width:118px}
.enemy-dist{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#ffe9b0}
.enemy-ac{font-size:15px;letter-spacing:.05em;color:#e6c3b6;text-transform:uppercase}
.tac-subhead{height:42px;display:flex;align-items:center;justify-content:space-between;padding:0 6px;flex:none;margin-top:2px;border-bottom:1px solid rgba(200,168,92,.42)}
.tac-subhead .tt{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#f8ebca}
.interact-row{display:grid;grid-template-columns:repeat(4,1fr);gap:8px;height:252px;flex:none}
.interact-card{display:flex;flex-direction:column;align-items:center;justify-content:flex-start;gap:4px;padding:10px 6px;border-radius:3px;border:1px solid rgba(150,128,84,.55);background:linear-gradient(180deg,rgba(34,29,20,.78),rgba(12,11,9,.86));cursor:pointer;text-align:center;box-shadow:inset 0 1px 0 rgba(255,230,170,.12),inset 0 -2px 4px rgba(0,0,0,.55)}
.interact-card:hover{filter:brightness(1.14);border-color:rgba(226,182,92,.8)}
.interact-slot{width:82px;height:82px;background:var(--img_slot_square) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center;flex:none}
.interact-slot img{width:54px;height:52px;object-fit:contain;filter:drop-shadow(0 2px 3px rgba(0,0,0,.8))}
.interact-name{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:18px;color:#f8ebca;line-height:1.08;white-space:nowrap;max-width:100%;overflow:hidden;text-overflow:ellipsis}
.interact-sub{font-size:15px;color:#d8ccae;line-height:1.15}

.tac-right{display:flex;flex-direction:column;gap:8px;height:830px;min-width:0}
.deck-head{height:56px;flex:none;padding:0 26px;flex-direction:row;align-items:center;justify-content:space-between}
.deck-head .dh-t{font-size:26px;letter-spacing:.03em;color:#f8ecce}
.deck-head .dh-s{font-size:15px;letter-spacing:.09em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif}
.action-deck{display:grid;grid-template-columns:repeat(7,1fr);gap:8px;flex:none}
.action-tile{position:relative;height:158px;border-radius:3px;border:1px solid rgba(150,128,84,.55);background:linear-gradient(180deg,rgba(36,30,21,.78),rgba(12,11,8,.86));display:flex;flex-direction:column;align-items:center;justify-content:center;gap:3px;cursor:pointer;color:#f2e7ca;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:15.5px;padding:4px 2px 2px;min-width:0;box-shadow:inset 0 1px 0 rgba(255,230,170,.12),inset 0 -2px 4px rgba(0,0,0,.55)}
.action-tile:hover{filter:brightness(1.15);border-color:rgba(226,182,92,.8)}
.action-tile.active{border-color:#e2b65c;box-shadow:0 0 14px rgba(226,182,92,.4),inset 0 0 12px rgba(226,182,92,.18)}
.action-slot{position:relative;width:96px;height:104px;flex:none;background:var(--img_slot_square) center/100% 100% no-repeat;display:flex;align-items:center;justify-content:center}
.action-slot img.act{width:60px;height:60px;object-fit:contain;filter:drop-shadow(0 2px 3px rgba(0,0,0,.85))}
.action-tile .tlbl{font-size:15.5px;line-height:1.05;text-shadow:0 1px 2px #000;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;max-width:100%}
.action-tile .key{position:absolute;top:4px;right:4px;font-size:15px;color:#f4e6c2;letter-spacing:.02em;font-family:"Avenir Next",sans-serif;text-shadow:0 1px 2px #000;z-index:2;background:rgba(12,10,8,.85);border:1px solid rgba(200,168,92,.45);border-radius:3px;padding:0 4px;line-height:17px;min-width:18px;text-align:center}
.slot-cnt{position:absolute;right:16px;bottom:15px;font-size:15px;font-weight:700;color:#fff3d0;background:linear-gradient(#3c2f18,#17120a);border:1px solid #c9a55a;border-radius:2px;padding:0 4px;line-height:19px;box-shadow:0 1px 2px #000;z-index:2}
.log-wrap{flex:1;display:flex;gap:10px;min-height:0}
.log-well{flex:1;display:flex;flex-direction:column;overflow:hidden;min-width:0}
.log-head{height:44px;flex:none;display:flex;align-items:center;justify-content:space-between;padding:0 14px;border-bottom:1px solid rgba(200,168,92,.42);font-size:15px;letter-spacing:.11em;text-transform:uppercase;color:#e4d7b6}
)HTML" + R"HTML(.log-lines{flex:1;overflow-y:auto;padding:8px 14px 10px;font-size:20px;line-height:1.45;display:flex;flex-direction:column;gap:3px;min-height:0}
.ll{display:flex;gap:8px}
.ll .turn{color:#c6b381;flex:none;font-size:15px;padding-top:2px;letter-spacing:.04em}
.ll .dmg{color:#ffa05f;font-weight:700}
.ll .heal{color:#8be08d;font-weight:700}
.ll .save{color:#7cc4ff}
.ll .magic{color:#c0a8ff}
.ll .crit{color:#ffd166;font-weight:700}
.ll .sys{color:#e4d9c0}
.ll b{color:#fff1cf}
/* Sage clock / pause socket (Tactics) */
.sage-panel{width:214px;flex:none;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:6px;border:0;border-radius:0;background:none;cursor:pointer;padding:0}
.sage-socket{position:relative;width:186px;height:230px;border-radius:96px 96px 12px 12px / 104px 104px 12px 12px;overflow:hidden;display:flex;align-items:flex-end;justify-content:center;
  background:linear-gradient(180deg,#0a0907,#1b1710);border:3px solid #8a7444;
  box-shadow:inset 0 3px 12px rgba(0,0,0,.95),inset 0 1px 0 rgba(255,230,170,.28),0 0 0 1px #241d12,0 6px 16px rgba(0,0,0,.85)}
.sage-socket::after{content:"";position:absolute;inset:6px;border:1px solid rgba(214,178,96,.55);border-radius:88px 88px 9px 9px / 96px 96px 9px 9px;pointer-events:none;box-shadow:inset 0 0 0 1px rgba(0,0,0,.5)}
.sage-socket img{width:100%;height:100%;object-fit:cover;object-position:50% 24%;display:block}
.sage-panel .sage-txt{width:100%;display:flex;flex-direction:column;align-items:center;gap:2px;padding:6px 6px 7px;border-radius:3px;border:1px solid #7a6844;background:linear-gradient(180deg,rgba(52,42,26,.95),rgba(16,13,9,.97));box-shadow:inset 0 1px 0 rgba(255,235,180,.2),0 2px 5px #000}
.sage-panel .st-main{font-family:"Palatino Linotype",Palatino,Georgia,serif;color:#ffe6a8;font-size:20px;text-shadow:0 1px 3px #000;letter-spacing:.03em;white-space:nowrap}
.sage-panel .st-sub{font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#9fe0ff;font-family:"Avenir Next",sans-serif;display:flex;align-items:center;gap:6px}
.sage-panel .st-sub .dot{width:8px;height:8px;background:#6fe08a;color:#6fe08a;box-shadow:0 0 7px #6fe08a}
.sage-panel:hover .sage-socket{filter:brightness(1.08)}
.sage-panel.paused .sage-socket{border-color:#ffb65c;box-shadow:0 0 22px rgba(255,175,80,.75),inset 0 0 14px rgba(255,175,80,.35),0 0 0 1px #241d12,0 6px 16px rgba(0,0,0,.85)}
.sage-panel.paused .st-main{color:#ffd08a}
.sage-panel.paused .st-sub{color:#ffcc85}
.sage-panel.paused .st-sub .dot{background:#ffb65c;color:#ffb65c;box-shadow:0 0 7px #ffb65c}

/* ---------- JOURNAL (assembled clean knotwork frame) ---------- */
.journal-frame{position:relative;width:100%;height:100%;padding:64px 78px 66px 78px;
  background-color:#14120e;
  background-image:linear-gradient(rgba(8,7,6,.28),rgba(6,5,4,.55)),var(--img_slate_well);background-size:auto,cover;background-position:center;
  border:2px solid #6a5a3d;border-radius:3px;box-shadow:inset 0 0 0 1px #241d12,inset 0 0 40px rgba(0,0,0,.7),0 4px 14px rgba(0,0,0,.8);overflow:hidden}
.jf-corner{position:absolute;width:108px;height:108px;z-index:2;background-size:100% 100%;background-repeat:no-repeat;pointer-events:none}
.jf-corner.tl{left:0;top:0;background-image:var(--img_knotwork_corner_tl)}
.jf-corner.tr{right:0;top:0;background-image:var(--img_knotwork_corner_tr)}
.jf-corner.bl{left:0;bottom:0;background-image:var(--img_knotwork_corner_bl)}
.jf-corner.br{right:0;bottom:0;background-image:var(--img_knotwork_corner_br)}
.jf-strip{position:absolute;z-index:1;pointer-events:none;background-repeat:repeat}
.jf-strip.top,.jf-strip.bottom{left:106px;right:106px;height:56px;background-image:var(--img_knotwork_strip_h);background-size:auto 100%;background-position:center}
.jf-strip.top{top:8px}
.jf-strip.bottom{bottom:8px}
.jf-strip.left,.jf-strip.right{top:106px;bottom:106px;width:52px;background-image:var(--img_knotwork_strip_v);background-size:100% auto;background-position:center}
.jf-strip.left{left:8px}
.jf-strip.right{right:8px}
.jf-trim{position:absolute;inset:56px 62px 58px 62px;border:2px solid rgba(214,178,96,.62);border-radius:2px;pointer-events:none;z-index:3;
  box-shadow:inset 0 0 0 1px rgba(0,0,0,.7),0 0 0 1px rgba(0,0,0,.55),inset 0 0 18px rgba(0,0,0,.55)}
.jf-rivet{position:absolute;width:26px;height:26px;z-index:4;background:var(--img_rivet_stud) center/100% 100% no-repeat;pointer-events:none;filter:drop-shadow(0 1px 2px #000)}
.jf-rivet.tl{left:46px;top:42px}.jf-rivet.tr{right:46px;top:42px}.jf-rivet.bl{left:46px;bottom:44px}.jf-rivet.br{right:46px;bottom:44px}
.journal-inner{position:relative;z-index:5;width:100%;height:100%;display:flex;flex-direction:column;gap:10px;padding:2px 4px}
.jhead{height:80px;display:flex;align-items:center;gap:10px;flex:none}
.jtitle{width:330px;height:76px;padding:0 26px;flex:none}
.jtitle .jt1{font-size:30px;line-height:1}
.jtitle .jt2{font-size:15px;letter-spacing:.13em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif;margin-top:2px}
.jtabs{display:flex;gap:6px;align-items:center;flex:none;padding:5px 8px;border-radius:3px;background:linear-gradient(180deg,rgba(8,7,5,.78),rgba(22,19,14,.55));border:2px solid #5c4e34;box-shadow:inset 0 3px 9px rgba(0,0,0,.85)}
.jtab{width:142px;height:56px;border:0;cursor:pointer;background:var(--img_oval_tab) center/100% 100% no-repeat;color:#e0d6be;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:18px;text-shadow:0 1px 2px #000,0 0 4px #000;filter:drop-shadow(0 2px 2px rgba(0,0,0,.85));transition:filter .12s;padding:0 10px;white-space:nowrap}
.jtab:hover{filter:brightness(1.18) drop-shadow(0 2px 2px rgba(0,0,0,.85));color:#fff2d2}
.jtab.active{color:#fff6d8;filter:drop-shadow(0 0 1px #ffe6a0) drop-shadow(0 0 1px #e2b65c) drop-shadow(0 0 8px rgba(255,205,95,.95)) brightness(1.22);
  background-image:radial-gradient(ellipse at 50% 48%,rgba(255,224,150,.34),rgba(255,224,150,0) 68%),var(--img_oval_tab)}
.jsearch-wrap{position:relative;flex:1;min-width:140px;display:flex;height:52px;border-radius:3px;
  background-image:linear-gradient(180deg,rgba(10,9,7,.5),rgba(5,4,3,.7)),var(--img_slate_well);background-size:auto,cover;background-position:center;
  border:2px solid #6a5a3d;box-shadow:inset 2px 2px 0 rgba(255,230,170,.10),inset 0 3px 9px rgba(0,0,0,.9),0 1px 0 rgba(0,0,0,.6)}
.jsearch-wrap::before{content:"";position:absolute;left:12px;top:14px;width:15px;height:15px;border:2px solid #d8ccae;border-radius:50%;pointer-events:none}
.jsearch-wrap::after{content:"";position:absolute;left:25px;top:28px;width:8px;height:2px;background:#d8ccae;transform:rotate(45deg);pointer-events:none}
.jsearch{flex:1;height:100%;border:0;background:transparent!important;color:#f6ebd0;padding:0 12px 0 40px;font-size:19px;outline:none;font-family:"Palatino Linotype",Palatino,Georgia,serif;min-width:0}
.jsearch::placeholder{color:#ecdfc2;opacity:1}
.jnew-btn{height:54px;padding:0 18px;flex:none;border-radius:3px;border:2px solid #c9a55a;cursor:pointer;color:#fff3d0;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:19px;letter-spacing:.04em;
  background-image:linear-gradient(rgba(20,16,10,.35),rgba(8,7,5,.6)),var(--img_stone_slab);background-size:auto,980px 93px;
  box-shadow:inset 0 2px 0 rgba(255,235,180,.3),inset 0 -2px 4px rgba(0,0,0,.75),0 2px 6px rgba(0,0,0,.7);text-shadow:0 1px 2px #000;white-space:nowrap}
.jnew-btn:hover{filter:brightness(1.15)}
.jbody{flex:1;display:grid;grid-template-columns:540px 1fr;grid-template-rows:minmax(0,1fr);gap:14px;min-height:0}
.jlist{display:flex;flex-direction:column;gap:8px;overflow-y:scroll;padding-right:6px;min-height:0}
.jrow{flex:none;min-height:112px;padding:10px 14px;border-radius:3px;border:1px solid rgba(150,128,84,.55);background:linear-gradient(180deg,rgba(34,29,20,.78),rgba(12,11,9,.86));cursor:pointer;text-align:left;color:#efe3c6;position:relative;display:flex;flex-direction:column;gap:4px;box-shadow:inset 0 1px 0 rgba(255,230,170,.1),inset 0 -2px 4px rgba(0,0,0,.5)}
.jrow:hover{filter:brightness(1.14);border-color:rgba(226,182,92,.75)}
.jrow.sel{border-color:#ffe08a;background:linear-gradient(180deg,rgba(96,72,28,.72),rgba(28,21,11,.94));box-shadow:0 0 0 1px #e2b65c,0 0 14px rgba(226,182,92,.45),inset 0 0 12px rgba(226,182,92,.18)}
.jrow-top{display:flex;align-items:flex-start;gap:8px;min-width:0;width:100%}
.jrow .jrt{flex:1;min-width:0;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;line-height:1.14;color:#fff1cf;padding-right:0;overflow:hidden;text-overflow:ellipsis;display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical}
.jrow .jrm{font-size:15px;color:#d8ccae;letter-spacing:.02em}
.jrow .jr-s{position:static;flex:0 0 auto;flex-shrink:0;align-self:flex-start}
.jreader{min-height:0;padding:16px 22px;display:flex;flex-direction:column;gap:8px;overflow-y:scroll}
.jr-kicker{display:flex;gap:8px;align-items:center;flex:none}
.jr-title{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:34px;line-height:1.08;color:#ffe9b0;text-shadow:0 2px 4px #000;margin:0;flex:none}
.jr-meta{font-size:16px;letter-spacing:.04em;color:#e0d6be;flex:none}
.jr-ref{font-size:15px;letter-spacing:.04em;color:#9c9078;flex:none;padding-top:2px}
.jr-rule{height:26px;flex:none;background:var(--img_knotwork_band) center/auto 26px repeat-x;opacity:.9;margin:2px 0}
.jr-body p{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;line-height:1.62;color:#efe3c6;margin:0 0 10px}
.jr-body p:first-child{margin-top:2px}
.dropcap{display:inline-flex;align-items:center;justify-content:center;width:52px;height:52px;float:left;margin:5px 3px 4px 0;border-radius:2px;
  font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:40px;line-height:1;color:#ffe9b0;
  background-image:linear-gradient(rgba(16,11,6,.3),rgba(6,4,2,.6)),var(--img_walnut_grain);background-size:cover;
  border:2px solid #c9a55a;box-shadow:inset 0 2px 0 rgba(255,235,180,.32),inset 0 -2px 4px rgba(0,0,0,.75),0 2px 5px rgba(0,0,0,.7);text-shadow:0 2px 3px #000}
.jr-note{margin-top:6px;padding:10px 14px;border-radius:3px;border:1px solid rgba(226,182,92,.55);background:linear-gradient(180deg,rgba(92,68,28,.28),rgba(20,16,10,.36));font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:19px;color:#f6e7c2;flex:none;box-shadow:inset 0 1px 0 rgba(255,235,180,.14)}
.jr-pad{height:460px;flex:none}
.jr-empty{padding:30px;text-align:center;font-family:serif;font-size:22px;color:#d8ccae}

/* ---------- MENU ---------- */
.menu-wrap{position:absolute;inset:0;display:flex;align-items:flex-start;justify-content:center;padding-top:10px;
  background:radial-gradient(ellipse 70% 55% at 50% 0%,#14110c 0%,#090807 58%,#060505 100%)}
.menu-tablet{position:relative;width:1850px;height:920px;border-style:solid;border-width:48px 109px 49px 121px;border-image:var(--img_frame_map) 8.013% 12.111% 8.18% 13.444% stretch;
  background-image:linear-gradient(rgba(20,18,14,.78),rgba(10,9,7,.86)),var(--img_stoneopt_slab);background-size:auto,cover;background-position:center;box-shadow:0 18px 50px rgba(0,0,0,.85)}
.menu-in{position:absolute;inset:0;display:flex;flex-direction:column;gap:12px}
.menu-head{height:74px;flex:none;padding:0 32px;flex-direction:row;align-items:center;justify-content:space-between}
.menu-head .mh1{font-size:30px;letter-spacing:.04em;color:#f8ecce}
.menu-head .mh2{font-size:15px;letter-spacing:.11em;text-transform:uppercase;color:#ecd9ac;font-family:"Avenir Next",sans-serif}
.menu-cols{flex:1;display:grid;grid-template-columns:860px 1fr;gap:18px;min-height:0}
.menu-col{display:flex;flex-direction:column;gap:10px;min-height:0}
.mcard{padding:12px 16px;border-radius:3px;border:1px solid rgba(150,128,84,.55);background:linear-gradient(180deg,rgba(30,26,18,.74),rgba(11,10,8,.84));display:flex;flex-direction:column;gap:8px;box-shadow:inset 0 1px 0 rgba(255,230,170,.12),inset 0 -2px 4px rgba(0,0,0,.55)}
.mcard h4{margin:0;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:23px;color:#ffe9b0;font-weight:400;letter-spacing:.03em}
.field-row{display:flex;align-items:center;gap:10px}
.field-lbl{width:150px;flex:none;font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#d8ccae}
)HTML" + R"HTML(.field-val{flex:1;height:46px;border-radius:3px;border:1px solid #6b5a36;background:rgba(8,7,5,.85);display:flex;align-items:center;padding:0 12px;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#f8ebca;letter-spacing:.03em;box-shadow:inset 0 2px 5px #000}
.field-val.right{justify-content:space-between}
.tel-row{display:flex;gap:8px;flex-wrap:wrap}
.tel-badge{flex:1 1 0;min-width:0;overflow:hidden;padding:8px 10px;border-radius:3px;border:1px solid rgba(150,128,84,.55);background:linear-gradient(180deg,rgba(30,26,18,.72),rgba(11,10,8,.82));display:flex;flex-direction:column;gap:3px;box-shadow:inset 0 1px 0 rgba(255,230,170,.1)}
.tel-badge .tb-v{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:15px;line-height:1.25;color:#f8ebca;display:flex;align-items:center;gap:8px;white-space:nowrap;overflow:hidden;min-width:0}
.tel-badge .tb-v img{width:16px;height:16px;flex:none}
.dot{width:9px;height:9px;border-radius:50%;display:inline-block;box-shadow:0 0 7px currentColor;background:currentColor;flex:none}
.tel-badge .tb-t{overflow:hidden;text-overflow:ellipsis;min-width:0;white-space:nowrap}
.dot.g{color:#63d26b}.dot.a{color:#e2b65c}.dot.r{color:#e05a44}
.tel-badge .tb-k{font-size:15px;letter-spacing:.08em;text-transform:uppercase;color:#d8ccae;white-space:nowrap}
.cap-row{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:4px 2px;border-bottom:1px dashed rgba(200,168,92,.24);font-size:20px}
.cap-row .ck{color:#e4d9c0}
.hud-toggle{display:flex;align-items:center;gap:14px;padding:6px 2px}
.switch{position:relative;width:76px;height:38px;border-radius:19px;border:1px solid #8a7442;background:linear-gradient(#241f15,#14110c);cursor:pointer;flex:none;box-shadow:inset 0 2px 5px #000}
.switch .knob{position:absolute;top:3px;left:4px;width:30px;height:30px;border-radius:50%;background:radial-gradient(circle at 35% 30%,#f7e2a6,#b98d42 60%,#6a4d1e);box-shadow:0 2px 5px rgba(0,0,0,.8),inset 0 1px 1px rgba(255,255,255,.5);transition:left .16s}
.switch.on{border-color:#e2b65c;background:linear-gradient(#4a3c1f,#2a2212);box-shadow:0 0 12px rgba(226,182,92,.45),inset 0 2px 5px rgba(0,0,0,.6)}
.switch.on .knob{left:40px}
.hud-toggle .ht-t{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:22px;color:#f8ebca}
.hud-toggle .ht-s{font-size:17px;color:#e0d6be;line-height:1.35}
.mnote{font-size:20px;line-height:1.45;color:#e4d9c0}
.mnote b{color:#f8ebca;font-weight:600}
.mnote .k{color:#e2b65c}
.pad-grid{display:grid;grid-template-columns:1fr 1fr;gap:4px 14px}
.pad-grid{display:grid;grid-template-columns:1fr 1fr;gap:4px 18px}
.pad-row{display:flex;align-items:center;justify-content:flex-start;gap:12px;padding:4px 2px;border-bottom:1px dashed rgba(200,168,92,.2);font-size:19px}
.pad-row .pk{display:inline-flex;align-items:center;justify-content:center;width:92px;min-width:92px;height:30px;padding:0 8px;border-radius:2px;background:linear-gradient(180deg,rgba(58,50,34,.96),rgba(22,18,12,.97));border:1px solid #c9a55a;color:#ffe6a8;font-size:16px;font-weight:700;letter-spacing:.04em;box-shadow:inset 0 1px 0 rgba(255,235,180,.25);flex:none}
.pad-row .pd{flex:1;min-width:0;text-align:left;color:#e0d6be;font-size:19px}

/* toast (inside screen) */
.toast{position:absolute;left:50%;bottom:126px;transform:translateX(-50%);z-index:80;padding:10px 20px;border-radius:3px;border:1px solid #e2b65c;background:linear-gradient(rgba(30,25,16,.95),rgba(12,10,8,.96));color:#fff1cf;font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:20px;box-shadow:0 8px 22px rgba(0,0,0,.85),0 0 14px rgba(226,182,92,.3);white-space:nowrap}

/* ---------- live app shell ---------- */
html,body{margin:0;padding:0;width:100%;height:100%;background:#050505;overflow:hidden}
#appWrap{position:fixed;inset:0;display:flex;align-items:center;justify-content:center;background:radial-gradient(circle at 50% 40%,#0c0b09,#040404 75%);overflow:hidden}
#liveHost{width:1920px;height:1080px;flex:none;transform-origin:50% 50%}
.map-world{background-size:100% 100%!important;background-repeat:no-repeat!important}
.equip-row.sel{border-color:#e2b65c;box-shadow:0 0 10px rgba(226,182,92,.35),inset 0 0 10px rgba(226,182,92,.15)}
.conn-err{position:absolute;left:50%;top:6px;transform:translateX(-50%);z-index:90;padding:6px 16px;border-radius:3px;border:1px solid #e0654d;background:rgba(30,12,9,.94);color:#ffd0c2;font-size:16px;letter-spacing:.04em;box-shadow:0 4px 14px rgba(0,0,0,.8)}

)HTML" + R"HTML(/* ---------- p4a-ui-fixes polish ---------- */
/* P1-2 status overlay (loading / main menu / replay / waiting) */
.status-overlay{position:absolute;inset:0;z-index:70;display:flex;align-items:center;justify-content:center}
.status-slab{width:940px;max-width:92%;padding:54px 64px;text-align:center;display:flex;flex-direction:column;align-items:center;gap:18px}
.status-slab .st-title{font-family:"Palatino Linotype",Palatino,Georgia,serif;font-size:44px;line-height:1.1;color:#ffe9b0;letter-spacing:.04em;text-shadow:0 2px 5px #000}
.status-slab .st-sub{font-size:22px;letter-spacing:.06em;color:#e4d9c0}
.status-slab .st-orb{width:92px;height:92px;border-radius:50%;border:2px solid #c9a55a;background:radial-gradient(circle at 50% 40%,#3a3224,#0a0806 78%);box-shadow:0 0 24px rgba(230,184,92,.4),inset 0 2px 6px rgba(255,235,180,.2)}
.screen.v-status .dock{display:none}
.dialog-chip{display:none;flex:none;height:38px;padding:0 14px;font-size:16px;letter-spacing:.08em;border-color:#8fc4ff;color:#e6f3ff;background:linear-gradient(180deg,rgba(24,52,88,.97),rgba(10,20,34,.98));box-shadow:0 0 14px rgba(110,175,255,.55),inset 0 1px 0 rgba(200,230,255,.35)}
.dialog-chip.on{display:inline-flex}
.map-chips .dialog-chip{height:26px;min-height:26px;padding:0 8px;line-height:24px;font-size:15px}
/* P1-9 banner Cancel button contrast */
.target-banner .btn-med{background-image:var(--img_button_med_focus);filter:brightness(1.3) contrast(1.1);font-weight:700;color:#fff8e6;border:2px solid #ffe08a;border-radius:3px;box-shadow:0 0 0 1px #2a2214,0 0 14px rgba(255,220,140,.55)}
/* P1-4 visibly muted unavailable actions */
.btn[disabled],.cmd-btn.disabled,.qs.disabled{opacity:.48;cursor:not-allowed;filter:grayscale(.35) brightness(.85)}
.btn[disabled]:hover,.cmd-btn.disabled:hover{filter:grayscale(.35) brightness(.85);transform:none}
.qs.disabled:hover .qs-slot{filter:none}
.equip-row.empty{cursor:default}
/* P1-12 / P1-5 / visuals: wide layout refinements */
.v-spells .content{display:flex;flex-direction:column}
.spells-top{height:auto;min-height:96px;flex-wrap:wrap;align-items:center;gap:10px;margin-bottom:10px;flex:none}
.spells-top .caster-toggle{flex-wrap:wrap;max-width:100%;min-width:0}
.spells-top .book-tabs{flex-wrap:wrap;min-width:0}
.level-pills{flex:1 1 100%;min-width:0;overflow-x:auto;overflow-y:hidden;justify-content:flex-start;height:96px}
.spells-grid{flex:1;min-height:0;height:auto}
.v-spells.armed .spells-grid{height:auto}
.enemy-hpbar{width:100%;flex:none}
.enemy-hpfill{display:block;width:100%}
/* Party / gear / journal polish */
.equip-list{gap:4px;padding-bottom:4px}
.equip-row{height:48px}
.filter-row{gap:4px;padding:0 4px 0 2px}
.chip-btn{padding:0 10px;font-size:15px;letter-spacing:.04em}
.backpack-grid{grid-template-columns:repeat(4,1fr);grid-template-rows:none;grid-auto-rows:148px;overflow-y:auto;align-content:start;gap:8px;padding:10px 10px 12px}
.bag-slot img{width:100px;height:100px;max-width:74%;max-height:74%}
.jhead{min-width:0}
.jtabs{flex:0 1 auto;min-width:0;overflow-x:auto;overflow-y:hidden;flex-wrap:nowrap}
.jtab{flex:0 0 auto}
.jsearch-wrap{flex:1 1 240px;min-width:160px}
.dropcap{margin:6px 10px 4px 0;padding:0 1px 2px}
)HTML" + R"HTML(/* ---------- responsive narrow / portrait second-monitor layout ---------- */
@media (max-aspect-ratio: 11/10), (max-width: 900px) and (orientation: portrait){
html,body{height:100%;overflow:hidden}
#appWrap{background:#070707}
#liveHost{width:100%!important;height:100%!important;transform:none!important}
.screen{width:100%;height:100%;display:flex;flex-direction:column;font-size:16px;overflow:hidden}
.screen *::-webkit-scrollbar{width:9px;height:9px}
#stripHost{flex:none;position:relative;z-index:30;min-width:0}
#mainHost{flex:1;min-height:0;min-width:0;display:flex;flex-direction:column;position:relative;z-index:5}
.screen .content,.screen.nostrip .content{position:relative;left:auto;right:auto;top:auto;bottom:auto;flex:1;min-height:0;min-width:0;overflow-y:auto;overflow-x:hidden;padding:8px 8px 32px;display:block}

/* shell: compact uniform 6-across party strip, slim status bar, targeted banner, dock */
.strip{position:relative;top:auto;left:auto;right:auto;height:auto;display:grid;grid-template-columns:repeat(6,minmax(0,1fr));align-items:stretch;gap:2px 3px;padding:3px 4px 2px;background-size:auto,980px 93px}
.member{max-width:none;min-width:0;height:100%;min-height:0;padding:2px 2px 2px;gap:1px;align-items:center;flex-direction:column;justify-content:flex-start;overflow:hidden}
.m-frame{position:relative;width:clamp(40px,8.5vw,50px);height:auto;aspect-ratio:2/3;flex:none;margin:0 auto;overflow:hidden;border-radius:2px;background:#15120d;box-shadow:0 0 0 1px rgba(124,105,70,.55)}
.m-frame img.mfr{display:none}
.m-portrait{position:absolute;inset:0;left:0;top:0;width:100%;height:100%;aspect-ratio:2/3;object-fit:cover;object-position:top center;border-radius:2px}
.m-info{flex:none;width:100%;min-width:0;padding:0;display:flex;flex-direction:column;align-items:center;gap:1px}
.m-name{font-size:15px;line-height:1.1;width:100%;text-align:center;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;overflow-wrap:normal}
.m-cls{display:flex;justify-content:center;width:100%;font-size:15px;gap:0;flex-wrap:nowrap;white-space:nowrap;line-height:1.05;overflow:hidden}
.m-cls-name{display:none}
.m-cls-lvl{display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:#e6d7ae}
.m-hptxt{display:none}
.m-hpbar2{width:100%;height:6px;min-height:6px;border-radius:2px;border-width:1px}
.m-status{display:none}
.member.active{border-color:#ffe08a;box-shadow:0 0 0 1px #e2b65c,0 0 10px rgba(230,184,92,.6),inset 0 0 8px rgba(230,184,92,.22)}
.strip-right{grid-column:1/-1;margin-left:0;width:100%;min-width:0;display:block}
.strip-plaque{width:100%;height:24px;min-height:24px;padding:0 18px 0 8px;flex:none;flex-direction:row;align-items:center;justify-content:flex-start}
.strip-plaque .sp1{display:none}
.strip-plaque .sp2{font-size:15px;letter-spacing:.04em;line-height:1.1;margin-top:0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;width:100%}
.sp-gem{right:7px;width:8px;height:8px}
.dock{position:relative;left:auto;right:auto;bottom:auto;flex:none;height:auto;display:grid;grid-template-columns:repeat(7,minmax(0,1fr));align-items:center;gap:4px;padding:5px 6px 6px;background-size:auto 10px,auto,auto 100%;z-index:40}
.dock-btn{height:auto;min-height:58px;flex-direction:column;gap:2px;padding:4px 1px;min-width:0;overflow:hidden}
.dock-socket{width:36px;height:36px;border-width:1px}
.dock-label{font-size:15px;letter-spacing:0;line-height:1.1;white-space:nowrap;max-width:100%;overflow:hidden;text-overflow:ellipsis}
.target-banner{display:none;position:relative;top:auto;left:auto;right:auto;transform:none;z-index:35;flex:none;margin:0 8px;height:auto;min-width:0;max-width:none;padding:6px 8px;gap:8px;flex-wrap:wrap;align-items:center}
.target-banner.show{display:flex;transform:none}
.target-banner .tb-ic{width:42px;height:42px}
.tb-text{flex:1 1 0;min-width:0}
.tb-kicker{font-size:15px;letter-spacing:.08em}
.tb-name{font-size:19px;max-width:100%}
.tb-sub{font-size:15px}
.tb-aim{flex:1 1 100%;order:5;white-space:normal;font-size:15px;text-align:left;padding:0}
.target-banner .btn-med{height:40px;padding:0 14px;font-size:17px;margin-left:auto}
.conn-err{position:fixed;left:8px;right:8px;top:6px;transform:none;font-size:15px;text-align:center}
.toast{position:fixed;left:8px;right:8px;bottom:84px;transform:none;white-space:normal;font-size:16px;text-align:center}

/* MAP */
.map-grid{display:flex;flex-direction:column;gap:8px;height:auto}
.map-frame{order:-1;height:auto;width:100%;border:0;border-radius:0}
.map-view{position:relative;width:100%;height:auto;aspect-ratio:auto;overflow:visible;background:none;cursor:default;display:flex;flex-wrap:wrap;gap:6px;align-items:flex-start}
.map-topbar{position:static;width:100%;flex:0 0 100%;flex-wrap:wrap;gap:4px;align-items:center;justify-content:space-between;pointer-events:auto}
.map-canvas{position:relative;inset:auto;flex:0 0 100%;width:100%;aspect-ratio:4/3;overflow:hidden;background:#04060a;border-style:solid;border-width:12px 17px 13px 17px;border-image:var(--img_frame_map) 8.013% 12.111% 8.18% 13.444% stretch}
.map-canvas .map-world{position:absolute;inset:0}
.map-left{height:auto;gap:8px;min-width:0;order:0}
.map-title{height:auto;padding:8px 14px}
.map-title .mt1{font-size:24px}
.map-title .mt2{font-size:15px;letter-spacing:.07em;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.map-info{height:auto;padding:8px 10px;gap:8px 10px}
.info-v{font-size:18px}
.gold-box{width:100%;max-width:190px;height:56px}
.gold-box .gv{font-size:20px;right:14px}
.exp-bar{width:100%}
.map-cmds{height:auto;gap:8px}
.cmd-btn{height:auto;min-height:62px;padding:6px 8px;gap:8px}
.cmd-btn img.cic{width:44px;height:44px}
.sage-orb{width:42px;height:54px}
.cmd-l{font-size:19px}
.cmd-s{font-size:15px;letter-spacing:.03em}
.map-quick{padding:8px 10px;gap:6px}
.mq-name{font-size:19px}
.mq-name small{font-size:15px}
.mq-slots{flex-wrap:wrap;gap:6px}
.qs{width:96px;height:145px}
.qs-slot{width:82px;height:74px}
.qs-slot img{width:50px;height:50px}
.qs-lbl{font-size:15px;max-width:96px;white-space:normal;overflow:visible;text-overflow:clip;overflow-wrap:break-word;line-height:1.15}
.qs-cnt{right:6px;bottom:4px;font-size:15px;line-height:18px}
.qi-row{flex-wrap:wrap}
.qi{flex:1 1 130px;min-width:0;height:56px;font-size:17px;padding:0 4px;gap:4px}
.qi-slot{width:40px;height:40px}
.qi-slot img{width:28px;height:28px}
.qi-txt b{font-size:16px;padding-right:18px}
.qi-txt small{font-size:15px}
.qi-cnt{font-size:15px;right:4px;bottom:3px}
.feat-pill{font-size:15px}
.chip{font-size:15px;height:26px;padding:0 7px}
.map-chips{position:static;flex-wrap:wrap;gap:3px;min-width:0;max-width:100%;flex:1 1 auto}
.map-chips .chip{max-width:100%;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;height:26px;min-height:26px;padding:0 6px;line-height:24px;font-size:15px}
.map-ctrls{position:static;gap:3px;flex:none}
.map-ctrl{height:32px;min-width:34px;padding:0 8px;font-size:19px}
.map-ctrl.reset{font-size:15px;padding:0 8px}
.map-callout{position:relative;left:auto;right:auto;bottom:auto;flex:1 1 240px;width:auto;min-width:0;padding:6px 8px;gap:8px;align-items:center;margin:0;z-index:5}
.map-callout img.cc-pin{width:34px;height:34px}
.map-callout .cc-t{font-size:17px}
.map-callout .cc-d{font-size:15px;line-height:1.3;margin-top:2px}
.map-callout .cc-k{font-size:15px}
.cc-body{padding-right:18px}
.cc-close{width:26px;height:26px;font-size:17px;line-height:22px;top:4px;right:4px}
.globe-wrap{position:relative;right:auto;bottom:auto;flex:none;align-self:flex-end;z-index:5}
.globe-wrap img.globe-housing{width:62px;height:80px}
.globe-plate{font-size:15px;letter-spacing:.05em;padding:2px 6px}
.map-token{width:22px;height:22px}
.map-token.active{width:28px;height:28px}
.map-pin .pin-img{width:26px;height:26px}
.map-pin .pl{font-size:15px;padding:1px 4px}

/* PARTY */
.party-grid{display:flex;flex-direction:column;gap:8px;height:auto}
.party-left{display:contents}
.party-name{order:1;height:84px;padding:8px 12px;flex-wrap:wrap;gap:2px 8px}
.party-name .pn1{font-size:24px}
.party-name .pn2{font-size:15px}
.party-idrow{order:2;display:flex;flex-direction:column;gap:8px;height:auto}
.portrait-well{width:100%;flex-direction:row;align-items:flex-start;gap:10px;padding:8px}
.portrait-frame{width:130px;height:204px;padding:5px}
.portrait-frame::after{inset:3px}
.pu-effects{flex:1 1 auto;align-self:flex-start;min-width:0;width:auto;height:auto;min-height:0}
.pu-eff{font-size:15px}
.identity{gap:8px}
.id-grid{gap:6px}
.id-card{padding:6px 8px}
.id-card .ik{font-size:15px}
.id-card .iv{font-size:17px}
.xp-card,.hp-card{padding:7px 9px;gap:4px}
.xp-top .xt{font-size:17px}
.xp-top .xv{font-size:15px}
.hp-big{font-size:22px}
.hp-big small{font-size:15px}
.hp-bar{height:12px}
.party-mid{order:3;height:auto;gap:6px}
.ability-head{height:auto;padding:8px 12px;flex-wrap:wrap;gap:2px 8px}
.ability-head .ct{font-size:21px}
.ability-head .cs{font-size:15px}
.stat-grid{gap:5px}
.stat-cell{height:56px;border-width:8px;border-image:var(--img_stat_cell) 27.06% fill / 8px / 0 stretch;gap:4px}
.stat-cell.abil{padding-left:4px}
.stat-cell .ab-n{font-size:17px;letter-spacing:.03em}
.stat-cell .ab-s{font-size:15px;letter-spacing:0}
.stat-cell .ab-v{font-size:26px}
.stat-cell .ab-m{font-size:16px}
.party-right{order:4;height:auto;gap:6px}
.subtabs{height:auto;padding:5px 4px;gap:4px;justify-content:center}
.subtab{width:124px;height:51px;flex:0 0 auto;font-size:17px;padding:0 4px}
.ledger{padding:10px 12px;overflow:visible;font-size:16px;line-height:1.4}
.ledger h3{font-size:19px;margin:0 0 4px}
.led-row{padding:4px 2px;gap:8px}
.led-row .lv{font-size:16px}
.led-row .lv.eff-hint{font-size:15px}
.led-total{font-size:17px}
.effect-row{gap:8px;padding:6px 2px}
.effect-row img{width:32px;height:36px}
.effect-row .en{font-size:17px}
.effect-row .ed{font-size:15px}
.feat-row{gap:8px;padding:6px 2px}
.feat-row .fn{font-size:17px}
.feat-row .fs{font-size:15px}
.party-bottom{order:5;grid-template-columns:repeat(3,minmax(0,1fr));height:auto;gap:6px}
.sum-card{padding:6px 4px;min-height:70px}
.sum-card .sv{font-size:26px}
.sum-card .sk{font-size:15px;letter-spacing:.04em;text-align:center}
.sum-card .ss{font-size:15px;text-align:center}

)HTML" + R"HTML(/* GEAR */
.gear-grid{display:flex;flex-direction:column;gap:8px;height:auto}
.gear-left,.gear-mid,.gear-right{height:auto;gap:6px}
.gear-plaque,.backpack-head,.detail-head{height:auto;min-height:46px;padding:6px 12px;flex-wrap:wrap;gap:2px 8px}
.gear-plaque .gt,.backpack-head .gt{font-size:21px}
.gear-plaque .gs,.backpack-head .gs{font-size:15px;letter-spacing:.05em}
.dsec{display:inline-block;flex:none;font-size:15px;letter-spacing:.1em;text-transform:uppercase;color:#ecd9ac;border:1px solid rgba(200,168,92,.5);border-radius:2px;padding:1px 6px;background:rgba(12,10,8,.55)}
.equip-list{overflow:visible;padding-right:0;gap:4px}
.equip-row{height:44px;gap:6px;padding:0 5px}
.equip-slot{width:36px;height:36px}
.equip-slot img{width:27px;height:27px}
.slot-name{width:76px;font-size:15px;letter-spacing:.02em}
.item-name{font-size:17px}
.gear-footer{height:auto;padding:7px 10px;gap:8px;flex-wrap:wrap}
.enc-wrap{flex:1 1 130px}
.gear-footer .gold-box{width:150px;height:50px}
.gear-footer .gold-box .gv{font-size:17px;right:8px}
.filter-row{flex-wrap:wrap;height:44px;gap:5px;padding:2px 0;align-items:center;overflow:visible}
.chip-btn{height:34px;padding:0 9px;font-size:15px}
.backpack-grid{grid-template-columns:repeat(4,minmax(0,1fr));grid-template-rows:none;grid-auto-rows:auto;gap:5px;padding:6px;overflow:visible}
.bag-slot{aspect-ratio:1/1}
.bag-slot img{width:58%;height:58%}
.bag-stack{right:4px;bottom:3px;font-size:15px;line-height:18px}
.bag-slot .rar{left:8px;top:6px;width:6px;height:6px}
.detail-head .dname{font-size:20px;min-width:0;flex:1 1 auto;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.detail-body{overflow:visible;padding:10px;gap:8px}
.detail-top{gap:8px}
.detail-icon{width:96px;height:96px}
.detail-icon img{width:64px;height:64px}
.stat-list{font-size:16px}
.stat-line{padding:3px 2px;gap:6px}
.stat-line .sk{font-size:15px}
.stat-line .sv{font-size:16px}
.compare-box{font-size:16px;padding:6px 8px}
.compare-box .cb-h{font-size:15px}
.cmp-line{font-size:15px}
.lore{font-size:16px;padding:2px 0 2px 8px}
.enc-impact{padding:6px 8px}
.enc-impact .ei-k{font-size:15px}
.enc-impact .ei-v{font-size:18px}
.ei-note,.pc-note,.ts-note{font-size:15px}
.prof-check{padding:6px 8px}
.prof-check .pc-k{font-size:15px}
.prof-check .pc-v{font-size:17px}
.transfer-strip{flex-wrap:wrap;padding:6px 8px}
.transfer-strip .ts-k{width:auto;font-size:15px}
.transfer-av{width:40px;height:40px}
.detail-actions{gap:6px;padding-top:4px}
.detail-actions .btn{height:48px;min-width:0;padding:0 10px;font-size:18px}

/* SPELLS */
.spells-top{height:auto;flex-wrap:wrap;gap:6px;margin-bottom:6px;align-items:stretch}
.caster-toggle{display:flex;flex-direction:column;align-items:stretch;flex-wrap:nowrap;gap:4px;padding:4px;width:100%}
.caster-btn{width:100%;height:auto;min-height:36px;padding:4px 9px;font-size:15px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;text-align:left;line-height:1.15}
.book-tabs{flex-wrap:wrap;gap:4px;width:100%}
.book-tab{width:auto;flex:1 1 90px;height:42px;font-size:16px;padding:0 6px}
.level-pills{height:auto;flex:1 1 100%;display:flex;flex-wrap:nowrap;justify-content:flex-start;gap:6px;padding:6px;overflow-x:auto;overflow-y:hidden;align-items:flex-start;-webkit-overflow-scrolling:touch}
.lvl-cell{flex:0 0 auto;width:78px;height:78px;gap:1px}
.lvl-cell.active::before{width:78px;height:46px;top:1px}
.lvl-pill{width:74px;height:auto;aspect-ratio:98/64;flex:0 0 auto;min-width:0}
.lvl-cnt{font-size:15px;padding:0 4px;line-height:17px}
.spells-grid{display:flex;flex-direction:column;gap:8px;height:auto}
.v-spells.armed .spells-grid{height:auto}
.v-spells.armed .spells-top{margin-top:0}
.spells-left,.spells-mid,.spells-right{height:auto}
.col-head{height:auto;min-height:38px;margin-bottom:4px;padding:0 4px;gap:6px}
.col-head .ct{font-size:20px}
.col-head .cs{font-size:15px;letter-spacing:.04em}
.ready-grid{grid-template-columns:repeat(3,minmax(0,1fr));gap:6px;overflow:visible;padding-right:0}
.ready-cell{height:auto;min-height:118px;gap:1px}
.ready-slot{width:100px;height:100px}
.ready-slot img{width:60px;height:60px}
.ready-cnt{right:10px;bottom:8px;font-size:15px;padding:0 4px;line-height:18px}
.ready-name{font-size:15px;max-width:100%;white-space:normal;overflow:visible;text-overflow:clip;overflow-wrap:break-word;line-height:1.15}
.ready-empty{font-size:16px;padding:10px}
.known-list{overflow:visible;padding-right:0;gap:5px}
.known-row{height:auto;min-height:68px;gap:8px;padding:5px 8px 5px 6px}
.known-ic{width:48px;height:48px;margin-left:2px}
.known-name{font-size:18px}
.known-meta{font-size:15px;white-space:normal}
.known-tags{gap:4px;padding-right:0}
.spell-head{height:auto;min-height:46px}
.spell-body{overflow:visible;padding:8px;gap:8px}
.spell-top{gap:8px}
.spell-icon-slot{width:100px;height:100px}
.spell-icon-slot img{width:68px;height:68px}
.spell-facts{gap:4px}
.fact{padding:4px 6px}
.fact .fk{font-size:15px;letter-spacing:.05em}
.fact .fv{font-size:16px}
.spell-desc{font-size:17px;line-height:1.45;overflow:visible;padding-right:0;flex:none}
.spell-actions{gap:4px}
.spell-actions .btn-lrg{height:52px;font-size:20px;padding:0 12px}
.spell-hint{font-size:15px}

/* TACTICS */
.tactics-grid{display:flex;flex-direction:column;gap:8px;height:auto}
.tac-left,.tac-right{display:contents}
.deck-head{order:1}
.action-deck{order:2}
.tac-head{order:3}
.enemy-list{order:4}
.tac-subhead{order:5}
.interact-row{order:6}
.log-wrap{order:7}
.tac-head,.deck-head{height:auto;min-height:44px;padding:6px 10px;flex-wrap:wrap;gap:2px 8px}
.tac-head .tt,.deck-head .dh-t{font-size:20px}
.tac-head .ts,.deck-head .dh-s{font-size:15px;letter-spacing:.04em}
.enemy-list{gap:6px;max-height:420px!important;overflow-y:auto}
.enemy-card{height:auto;min-height:84px;padding:6px 8px;gap:8px}
.enemy-crest{width:64px;height:64px}
.enemy-crest::after{inset:8px}
.enemy-crest img{width:38px;height:38px}
.enemy-main{gap:3px}
.enemy-name{font-size:18px}
.enemy-sub{font-size:15px}
.enemy-hpbar{height:10px}
.enemy-state{font-size:15px}
.enemy-side{width:74px;gap:2px}
.enemy-dist{font-size:17px}
.enemy-ac{font-size:15px}
.tac-subhead{height:auto;min-height:36px;padding:4px 4px;margin-top:0;gap:6px;flex-wrap:wrap}
.tac-subhead .tt{font-size:18px}
.interact-row{grid-template-columns:repeat(2,minmax(0,1fr));gap:6px;height:auto!important;min-height:0!important;max-height:420px!important}
.interact-card{padding:7px 4px;gap:3px}
.interact-slot{width:64px;height:64px}
.interact-slot img{width:44px;height:42px}
.interact-name{font-size:16px}
.interact-sub{font-size:15px}
.action-deck{grid-template-columns:repeat(4,minmax(0,1fr));gap:5px}
.action-tile{height:auto;min-height:0;font-size:15px;padding:2px 1px 2px;gap:1px}
.action-slot{width:100%;max-width:68px;height:auto;aspect-ratio:96/104}
.action-slot img.act{width:40px;height:40px}
.action-tile .tlbl{font-size:15px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;line-height:1.1}
.action-tile .key{top:2px;right:2px;font-size:15px;padding:0 3px;line-height:16px}
.slot-cnt{right:5px;bottom:4px;font-size:15px;line-height:17px;padding:0 3px}
.log-wrap{flex-direction:column;gap:6px;min-height:0}
.log-well{min-height:170px;max-height:320px}
.log-head{height:38px;padding:0 10px;font-size:15px}
.log-lines{padding:6px 10px 8px;font-size:16px;line-height:1.4;gap:2px}
.ll .turn{font-size:15px}
.sage-panel{width:100%;flex-direction:row;gap:10px;padding:4px 0;justify-content:center}
.sage-socket{width:126px;height:156px;border-radius:66px 66px 10px 10px / 72px 72px 10px 10px;border-width:2px}
.sage-socket::after{inset:4px;border-radius:60px 60px 8px 8px / 66px 66px 8px 8px}
.sage-panel .sage-txt{width:auto;min-width:0;flex:0 1 auto;padding:5px 10px}
.sage-panel .st-main{font-size:18px}
.sage-panel .st-sub{font-size:15px}

)HTML" + R"HTML(/* JOURNAL */
.journal-frame{padding:22px 18px 20px}
.jf-corner{width:46px;height:46px}
.jf-strip.top,.jf-strip.bottom{left:44px;right:44px;height:22px}
.jf-strip.top{top:4px}
.jf-strip.bottom{bottom:4px}
.jf-strip.left,.jf-strip.right{top:44px;bottom:44px;width:20px}
.jf-strip.left{left:4px}
.jf-strip.right{right:4px}
.jf-trim{inset:20px 17px}
.jf-rivet{width:14px;height:14px}
.jf-rivet.tl{left:13px;top:11px}.jf-rivet.tr{right:13px;top:11px}.jf-rivet.bl{left:13px;bottom:11px}.jf-rivet.br{right:13px;bottom:11px}
.journal-inner{gap:6px;padding:0}
.jhead{height:auto;flex-wrap:wrap;gap:5px;align-items:stretch}
.jtitle{width:auto;height:auto;padding:5px 12px;flex:1 1 100%}
.jtitle .jt1{font-size:22px}
.jtitle .jt2{font-size:15px;letter-spacing:.05em}
.jtabs{flex:1 1 100%;flex-wrap:nowrap;gap:4px;padding:4px;overflow-x:auto;overflow-y:hidden;justify-content:flex-start;-webkit-overflow-scrolling:touch}
.jtab{width:auto;min-width:106px;height:42px;font-size:15px;padding:0 10px;flex:0 0 auto}
.jsearch-wrap{flex:1 1 100%;min-width:0;height:42px}
.jsearch{-webkit-appearance:none;appearance:none;font-size:16px;padding:0 8px 0 32px}
.jsearch-wrap::before{left:9px;top:11px;width:13px;height:13px}
.jsearch-wrap::after{left:20px;top:23px;width:7px;height:2px}
.jbody{display:flex;flex-direction:column;gap:8px;min-height:0}
.jlist{overflow-y:auto;max-height:300px;padding-right:4px;gap:6px;flex:none}
.jrow{min-height:78px;padding:7px 9px;gap:3px}
.jrow .jrt{font-size:17px;line-height:1.15;padding-right:0}
.jrow .jrm{font-size:15px}
.jrow .jr-s{position:static;top:auto;right:auto}
.jreader{overflow:visible;padding:10px 12px;gap:6px}
.jr-kicker{gap:5px;flex-wrap:wrap}
.jr-title{font-size:24px}
.jr-meta{font-size:15px}
.jr-rule{height:18px;background-size:auto 18px}
.jr-body p{font-size:17px;line-height:1.5;margin:0 0 8px}
.dropcap{width:34px;height:34px;font-size:26px;margin:3px 2px 2px 0}
.jr-note{font-size:16px;padding:8px 10px}
.jr-pad{height:0}
.jr-empty{font-size:17px;padding:16px}

/* MENU */
.menu-wrap{position:relative;inset:auto;padding:0;align-items:stretch;justify-content:flex-start;min-height:100%;border-radius:0}
.menu-tablet{width:100%;height:auto;border-width:14px 18px 14px 20px;overflow:hidden}
.menu-in{position:relative;inset:auto;gap:8px}
.menu-head{height:auto;padding:7px 10px;flex-wrap:wrap;gap:2px 8px}
.menu-head .mh1{font-size:20px}
.menu-head .mh2{font-size:15px;letter-spacing:.04em;white-space:normal}
.menu-cols{display:flex;flex-direction:column;gap:8px;min-height:0}
.menu-col{gap:8px}
.mcard{padding:8px 10px;gap:6px}
.mcard h4{font-size:19px}
.field-row{flex-wrap:wrap;gap:4px}
.field-lbl{width:100%;font-size:15px;letter-spacing:.05em}
.field-val{flex:1 1 100%;min-width:0;height:40px;font-size:17px;padding:0 8px;gap:6px}
.field-val > span:first-child{overflow:hidden;text-overflow:ellipsis;white-space:nowrap;min-width:0}
.tel-row{flex-direction:column;gap:5px}
.tel-badge{flex:1 1 100%;padding:6px 8px;min-width:0}
.tel-badge .tb-k{font-size:15px}
.tel-badge .tb-v{font-size:15px;white-space:normal;flex-wrap:wrap;line-height:1.3;gap:5px}
.tel-badge .tb-t{white-space:normal;overflow:visible;text-overflow:clip;min-width:0;word-break:break-word}
.cap-row{font-size:16px;gap:16px;flex-wrap:wrap;padding:4px 0}
.cap-row .chip{flex:none}
.cap-row .ck{min-width:0;flex:1 1 auto}
.hud-toggle{gap:8px;flex-wrap:wrap}
.hud-toggle .ht-t{font-size:19px}
.hud-toggle .ht-s{font-size:15px}
.mnote{font-size:16px;line-height:1.42}
.pad-grid{grid-template-columns:1fr;gap:0}
.pad-row{gap:8px;padding:4px 0;font-size:15px}
.pad-row .pk{width:84px;min-width:84px;height:28px;font-size:15px;padding:0 4px}
.pad-row .pd{font-size:15px}
.menu-actions{display:flex;flex-wrap:wrap;gap:6px;margin-top:4px}
.menu-actions .btn{flex:1 1 auto;height:44px;min-height:44px;padding:0 12px;font-size:17px}
.menu-actions .btn.btn-lrg{height:46px;padding:0 14px;font-size:18px}
.menu-actions .chip{margin-left:0!important;height:34px}
}
@media (max-width:499px){
.m-frame{width:42px}
.m-hpbar2{height:5px;min-height:5px}
}
@media (hover:none) and (max-aspect-ratio: 11/10), (hover:none) and (max-width: 900px) and (orientation: portrait){
.screen button:hover,.screen .btn:hover{filter:none;transform:none}
.member:hover{transform:none;border-color:rgba(124,105,70,.5)}
.member.active:hover{border-color:#e2b65c}
.dock-btn:hover{border-color:rgba(150,128,84,.42)}
.dock-btn.active:hover{border-color:#e2b65c}
.map-pin:hover .pin-img,.globe-wrap:hover{transform:none}
}
)HTML" + R"HTML(
</style>
</head>
<body>
<div id="appWrap"><div id="liveHost"></div></div>
<script>
// Live Peanuts-Native / Eden Duo companion Web App.
// Assets are decoded at runtime from the player's own IWD2 install:
// /api/asset?type=mos /api/asset?type=bam /api/asset?type=bmp /api/asset?type=map
var TOKEN = new URLSearchParams(location.search).get("t") || "";
var BOOT = "b" + Math.random().toString(36).slice(2) + Date.now().toString(36);
var API = "/api/snapshot?t=" + encodeURIComponent(TOKEN);
function assetBase() { return "/api/asset?t=" + encodeURIComponent(TOKEN); }
function bamUrl(name, frame) { return assetBase() + "&type=bam&name=" + encodeURIComponent(name) + "&frame=" + (frame || 0); }
function bmpUrl(name) { return assetBase() + "&type=bmp&name=" + encodeURIComponent(name); }
function mapUrl(area, v) { return assetBase() + "&type=map&name=" + encodeURIComponent(area || "") + "&v=" + (Number(v) || 0); }
function effectUrl(e) { return assetBase() + "&type=bam&name=" + encodeURIComponent(e.icon || "STATES2") + "&frame=" + (e.frame || 0); }
function esc(value) {
  return String(value === undefined || value === null ? "" : value).replace(/[&<>"']/g, function (c) {
    return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c];
  });
}
function fmtNum(n) { return Number(n || 0).toLocaleString("en-US"); }
function fmtMod(score) {
  var mod = Math.floor(((Number(score) || 10) - 10) / 2);
  return (mod >= 0 ? "+" : "") + mod;
}
function fmtSigned(n) { n = Number(n) || 0; return (n >= 0 ? "+" : "") + n; }
function plural(n, one, many) { n = Number(n) || 0; return n + " " + (n === 1 ? one : (many || (one + "s"))); }
var CLASS_NAMES = {
  CLERIC_ILMATER: "Cleric of Ilmater", CLERIC_LATHANDER: "Cleric of Lathander", CLERIC_SELUNE: "Cleric of Selûne",
  CLERIC_HELM: "Cleric of Helm", CLERIC_OGHMA: "Cleric of Oghma", CLERIC_TEMPUS: "Cleric of Tempus",
  CLERIC_BANE: "Cleric of Bane", CLERIC_MASK: "Cleric of Mask", CLERIC_TALOS: "Cleric of Talos",
  MONK_OLD_ORDER: "Monk of the Old Order", MONK_BROKEN_ONES: "Monk of the Broken Ones", MONK_DARK_MOON: "Monk of the Dark Moon",
  PALADIN_ILMATER: "Paladin of Ilmater", PALADIN_HELM: "Paladin of Helm", PALADIN_MYSTRA: "Paladin of Mystra",
  WIZARD_ABJURER: "Abjurer", WIZARD_CONJURER: "Conjurer", WIZARD_DIVINER: "Diviner", WIZARD_ENCHANTER: "Enchanter",
  WIZARD_EVOKER: "Evoker", WIZARD_ILLUSIONIST: "Illusionist", WIZARD_NECROMANCER: "Necromancer", WIZARD_TRANSMUTER: "Transmuter"
};
var RACE_NAMES = {
  ELF_DROW: "Drow", ELF_WILD: "Wild Elf", DWARF_GOLD: "Gold Dwarf", DWARF_GRAY: "Gray Dwarf",
  HALFLING_STRONGHEART: "Strongheart Halfling", HALFLING_GHOSTWISE: "Ghostwise Halfling", GNOME_DEEP: "Deep Gnome",
  HUMAN_AASIMAR: "Aasimar", HUMAN_TIEFLING: "Tiefling", HALF_ORC: "Half-Orc", HALF_ELF: "Half-Elf"
};
var EFFECT_HINTS = {
  "Day Blindness": "-1 to saves/rolls in daylight",
  "Bless": "+1 morale to attack rolls and saves vs fear",
  "Bane": "-1 to attack rolls and saves vs fear"
};
function titleCaseWords(raw) {
  var words = String(raw || "").replace(/_/g, " ").trim().split(/\s+/).filter(function (w) { return w.length > 0; });
  return words.map(function (w, i) {
    var low = w.toLowerCase();
    if (i > 0 && /^(of|the|and|de|la|von|in|on|to)$/.test(low)) return low;
    return low.charAt(0).toUpperCase() + low.slice(1);
  }).join(" ");
}
function humanizeEnum(value, table) {
  var raw = String(value === undefined || value === null ? "" : value).trim();
  if (!raw) return "";
  if (table && table[raw]) return table[raw];
  return titleCaseWords(raw);
}
function haptic(kind) {
  try { if (window.Iwd2Shell && typeof window.Iwd2Shell.haptic === "function") window.Iwd2Shell.haptic(kind); } catch (e) {}
}
function imgTag(src, cls, style) {
  return '<img class="' + (cls || "") + '" src="' + esc(src) + '"' + (style ? ' style="' + style + '"' : "") + ' alt="" onerror="this.style.visibility=\'hidden\'">';
}
function htmlToEl(html) {
  if (!html) return null;
  var t = document.createElement("template");
  t.innerHTML = html.trim();
  return t.content.firstElementChild;
}
function setText(id, text) {
  var el = document.getElementById(id);
  if (el && el.textContent !== String(text)) el.textContent = String(text);
}

// Named slice recipes from companion-kit (4x source boxes; the client always
// passes canonical 1x coordinates, the server multiplies by 4 for HD packs).
var SLICES = {
  stone_slab: { mos: "GACTN008", b: [20, 26, 1980, 212] },
  slate_well: { mos: "GUIREC08", b: [79, 314, 920, 1636] },
  slate_log_well: { mos: "GUWBTP38", b: [430, 76, 2688, 928] },
  walnut_grain: { mos: "GUIINV08", b: [2320, 90, 3098, 172] },
  wood_plaque: { mos: "GUIREC08", b: [79, 78, 921, 238] },
  wood_plaque_wide: { mos: "GUIREC08", b: [998, 78, 1527, 238] },
  wood_plaque_jrnl: { mos: "GUIJRNL", b: [915, 74, 1935, 235] },
  wood_plaque_map: { mos: "GUIMAPAB", b: [2655, 68, 3118, 155] },
  wood_plaque_inv: { mos: "GUIINV08", b: [2298, 74, 3116, 186] },
  mosaic_pill: { mos: "GUIJRNL", b: [64, 4, 294, 56] },
  pill_strip: { mos: "GUIJRNL", b: [62, 0, 2262, 62] },
  knotwork_band: { mos: "GUIJRNL", b: [96, 100, 840, 236] },
  knotwork_vertical: { mos: "GUIJRNL", b: [12, 90, 84, 434] },
  knotwork_strip_h: { mos: "GUIJRNL", b: [500, 1535, 2500, 1655] },
  knotwork_strip_v: { mos: "GUIJRNL", b: [92, 400, 212, 1400] },
  knotwork_corner_tl: { mos: "GUIJRNL", b: [0, 0, 360, 360] },
  knotwork_corner_tr: { mos: "GUIJRNL", b: [2840, 0, 3200, 360] },
  knotwork_corner_bl: { mos: "GUIJRNL", b: [0, 1372, 360, 1732] },
  knotwork_corner_br: { mos: "GUIJRNL", b: [2840, 1372, 3200, 1732] },
  rivet_stud: { mos: "GUIJRNL", b: [842, 10, 892, 60] },
  brass_corner: { mos: "GUIJRNL", b: [232, 236, 332, 336] },
  mosaic_medallion_a: { mos: "GUWBTP38", b: [118, 388, 308, 568] },
  mosaic_medallion_b: { mos: "GUWBTP38", b: [118, 616, 308, 796] },
  mosaic_spandrel: { mos: "GCOMM008", b: [2295, 140, 2398, 320] },
  stone_medallion: { mos: "GUIINV08", b: [1180, 225, 2020, 1065] },
  stoneopt_slab: { mos: "STONEOPT", b: [1960, 290, 3040, 1520] },
  stoneopt_panel: { mos: "STONEOPT", b: [0, 0, 3200, 1732] },
  gold_coins: { mos: "GUWBTP38", b: [2798, 78, 3175, 250] },
  world_globe: { mos: "GUIMAPAB", b: [2778, 1248, 3002, 1472], mask: "circle" },
  globe_housing: { mos: "GUIMAPAB", b: [2648, 1058, 3112, 1648] },
  pause_sage_orb: { mos: "GCOMM008", b: [2948, 8, 3196, 420] },
  guardian_statue: { mos: "GUIREC08", b: [1580, 1440, 1900, 1732] },
  stone_socket: { mos: "GUIREC08", b: [1870, 1455, 2140, 1725], mask: "circle" },
  map_toggle_socket: { mos: "GUIMAPAB", b: [2656, 208, 2750, 304] },
  frame_journal: { mos: "GUIJRNL", b: [0, 0, 3200, 1732] },
  frame_map: { mos: "GUIMAPAB", b: [40, 4, 2630, 1728] },
  frame_record: { mos: "GUIREC08", b: [0, 0, 994, 1732] },
  frame_spell: { mos: "GUISPL08", b: [0, 0, 994, 1732] },
  frame_inv: { mos: "GUIINV08", b: [0, 0, 994, 1700] },
  pip_frame_record: { mos: "GUIREC08", b: [1540, 40, 3160, 1470] },
  portrait_bay_cell: { mos: "GACTN008", b: [2012, 0, 2208, 240] },
  portrait_bay_solid: { mos: "GACTN008", b: [2012, 0, 2208, 240] },
  slot_square: { mos: "GUISPL08", b: [1153, 301, 1303, 451] },
  slot_circle: { mos: "GUISPL08", b: [988, 293, 1148, 453] },
  stat_cell: { mos: "GUIREC08", b: [1195, 748, 1365, 918] },
  spell_row: { mos: "GUISPL08", b: [1975, 302, 2860, 460] },
  button_med: { bam: "GBTNMED", frame: 1 },
  button_med_focus: { bam: "GBTNMED", frame: 0 },
  button_med_down: { bam: "GBTNMED", frame: 2 },
  button_lrg: { bam: "GBTNLRG", frame: 1 },
  button_lrg_focus: { bam: "GBTNLRG", frame: 0 },
  button_lrg_down: { bam: "GBTNLRG", frame: 2 },
  button_std: { bam: "GBTNSTD", frame: 1 },
  button_std_focus: { bam: "GBTNSTD", frame: 0 },
  oval_tab: { mos: "GUIREC08", b: [1745, 104, 1999, 190], mask: "oval" },
  oval_tab_wide: { mos: "GUIREC08", b: [2073, 104, 2327, 190], mask: "oval" },
  oval_lvl_1: { mos: "GUISPL08", b: [2968, 265, 3124, 369], mask: "oval" },
  oval_lvl_2: { mos: "GUISPL08", b: [2968, 423, 3124, 527], mask: "oval" },
  oval_lvl_3: { mos: "GUISPL08", b: [2968, 581, 3124, 685], mask: "oval" },
  oval_lvl_4: { mos: "GUISPL08", b: [2968, 739, 3124, 843], mask: "oval" },
  oval_lvl_5: { mos: "GUISPL08", b: [2968, 897, 3124, 1001], mask: "oval" },
  oval_lvl_6: { mos: "GUISPL08", b: [2968, 1049, 3124, 1153], mask: "oval" },
  oval_lvl_7: { mos: "GUISPL08", b: [2968, 1205, 3124, 1309], mask: "oval" },
  oval_lvl_8: { mos: "GUISPL08", b: [2968, 1358, 3124, 1462], mask: "oval" },
  oval_lvl_9: { mos: "GUISPL08", b: [2968, 1521, 3124, 1625], mask: "oval" },
  nav_party: { mos: "GCOMM008", b: [2428, 68, 2536, 186] },
  nav_gear: { mos: "GCOMM008", b: [2552, 62, 2688, 182] },
  nav_spells: { mos: "GCOMM008", b: [2690, 74, 2812, 186] },
  nav_map: { mos: "GCOMM008", b: [2400, 195, 2530, 325] },
  nav_journal: { mos: "GCOMM008", b: [2540, 240, 2690, 350] },
  nav_menu: { mos: "GCOMM008", b: [2670, 215, 2805, 315] },
  nav_record: { mos: "GCOMM008", b: [2428, 68, 2536, 186] },
  nav_inventory: { mos: "GCOMM008", b: [2552, 62, 2688, 182] },
  nav_tactics: { bam: "GUIBTACT", frame: 45 },
  act_select_all: { mos: "GCOMM008", b: [2310, 12, 2398, 130] },
  act_ai: { mos: "GCOMM008", b: [2308, 325, 2398, 420] },
  act_rest: { mos: "GCOMM008", b: [2835, 20, 2950, 140] },
  combat_attack: { bam: "GUIBTACT", frame: 12 },
  combat_guard: { bam: "GUIBTACT", frame: 0 },
  combat_weapon: { bam: "GUIBTACT", frame: 36 },
  combat_spell: { bam: "GUIBTACT", frame: 40 },
  combat_item: { bam: "GUIBTACT", frame: 16 },
  combat_thief: { bam: "GUIBTACT", frame: 24 },
  combat_bard: { bam: "GUIBTACT", frame: 56 },
  combat_turn: { bam: "GUIBTACT", frame: 88 },
  combat_crown: { bam: "GUIBTACT", frame: 84 },
  combat_rest: { bam: "GUIBTACT", frame: 8 },
  combat_talk: { bam: "GUIBTACT", frame: 32 },
  combat_search: { bam: "GUIBTACT", frame: 48 },
  combat_blade: { bam: "GUIBTACT", frame: 68 },
  combat_axe: { bam: "GUIBTACT", frame: 96 },
  combat_bow: { bam: "GUIBTACT", frame: 44 },
  cont_chest: { bam: "CONTCHST", frame: 0 },
  cont_ground: { bam: "CONTGRND", frame: 0 },
  cont_barrel: { bam: "CONTBARL", frame: 0 },
  cont_body: { bam: "CONTBODY", frame: 0 },
  icon_key: { bam: "IKEY01", frame: 0 },
  enemy_worg: { bam: "ISNAKEB", frame: 0 },
)HTML" + R"HTML(  pin_00: { bam: "MAPICONS", frame: 0 }, pin_01: { bam: "MAPICONS", frame: 1 },
  pin_03: { bam: "MAPICONS", frame: 3 }, pin_04: { bam: "MAPICONS", frame: 4 },
  pin_05: { bam: "MAPICONS", frame: 5 }, pin_06: { bam: "MAPICONS", frame: 6 },
  pin_07: { bam: "MAPICONS", frame: 7 }, pin_09: { bam: "MAPICONS", frame: 9 },
  pin_11: { bam: "MAPICONS", frame: 11 }, pin_15: { bam: "MAPICONS", frame: 15 },
  pin_16: { bam: "MAPICONS", frame: 16 }, pin_18: { bam: "MAPICONS", frame: 18 },
  pin_19: { bam: "MAPICONS", frame: 19 }, pin_21: { bam: "MAPICONS", frame: 21 },
  pin_22: { bam: "MAPICONS", frame: 22 }
};
function sliceUrl(spec) {
  if (spec.bam) return bamUrl(spec.bam, spec.frame || 0);
  var x = Math.round(spec.b[0] / 4), y = Math.round(spec.b[1] / 4);
  var x2 = Math.round(spec.b[2] / 4), y2 = Math.round(spec.b[3] / 4);
  var w = Math.max(1, x2 - x), h = Math.max(1, y2 - y);
  var url = assetBase() + "&type=mos&name=" + encodeURIComponent(spec.mos) + "&crop=" + x + "," + y + "," + w + "," + h;
  if (spec.mask) url += "&mask=" + spec.mask;
  return url;
}
var A = {};
Object.keys(SLICES).forEach(function (k) { A[k] = sliceUrl(SLICES[k]); });
A.ar1000_map = "";
(function () {
  var rules = Object.keys(A).map(function (k) { return "--img_" + k + ":url('" + A[k] + "');"; }).join("");
  var st = document.createElement("style");
  st.textContent = ":root{" + rules + "}";
  document.head.appendChild(st);
})();

var LISTS = ["Bard", "Cleric", "Druid", "Paladin", "Ranger", "Sorcerer", "Wizard", "Domain"];
var SLOT_NAMES = {
  0: "Neck", 1: "Armor", 2: "Belt", 3: "Boots", 4: "Cloak", 5: "Gloves", 6: "Head",
  7: "Ring I", 8: "Ring II", 9: "Off Hand", 11: "Ammo I", 12: "Ammo II", 13: "Ammo III",
  14: "Ammo IV", 15: "Quick I", 16: "Quick II", 17: "Quick III",
  43: "Main Hand I", 44: "Off Hand I", 45: "Main Hand II", 46: "Off Hand II",
  47: "Main Hand III", 48: "Off Hand III", 49: "Main Hand IV", 50: "Off Hand IV"
};
var XP_TABLE = [0, 1000, 3000, 6000, 10000, 15000, 21000, 28000, 36000, 45000, 55000, 66000, 78000, 91000, 105000, 120000, 136000, 153000, 171000, 190000, 210000];

)HTML" + R"HTML(var SNAPSHOT = null;
var D = { party: [], enemies: [], doors: [], containers: [] };
var S = {
  view: "map", active: 0, toast: null, _toastTimer: null, _armTimer: null,
  mapZoom: 1, mapGlobe: false, mapCalloutClosed: false, mapSel: null,
  gearSel: null, gearFilter: "All",
  spellList: null, spellLevel: 1, spellSel: null,
  partyTab: "Combat",
  journalFilter: "All", journalSel: null, journalSearch: "",
  tacticsSel: null, actionActive: null,
  cleanHud: false, padStatus: null,
  mapImgKey: "", mapImgUrl: "", mapImgArea: "", mapWanted: null,
  mapImgInFlight: false, mapImgToken: 0, mapImgTimer: null, mapImgLastReq: 0,
  lastGood: 0, lastError: "", lastRenderJson: ""
};
function toast(msg) {
  S.toast = msg;
  if (S._toastTimer) clearTimeout(S._toastTimer);
  S._toastTimer = setTimeout(function () { S.toast = null; render(); }, 2200);
}
function normMember(raw, idx) {
  var m = raw || {};
  var ab = m.abilities || {};
  var sv = m.saves || {};
  var enc = m.encumbrance || {};
  var present = !!m.present;
  return {
    idx: idx, id: m.id, present: present,
    name: present ? (m.name || ("#" + m.id)) : ("#" + m.id + " (missing)"),
    full: present ? (m.name || ("#" + m.id)) : "Missing member",
    cls: m.class_name ? humanizeEnum(m.class_name, CLASS_NAMES) : "Adventurer",
    race: m.race_name ? humanizeEnum(m.race_name, RACE_NAMES) : "—",
    lvl: m.level || 0, hp: m.hp || 0, max: m.max_hp || 0, max_hp: m.max_hp || 0,
    xp: m.xp || 0, gold: m.gold || 0, ac: m.ac || 0, bab: m.bab || 0,
    saves: { fort: sv.fort || 0, ref: sv.ref || 0, will: sv.will || 0 },
    abilities: {
      STR: { s: ab.str || 0, m: fmtMod(ab.str), full: "Strength" },
      DEX: { s: ab.dex || 0, m: fmtMod(ab.dex), full: "Dexterity" },
      CON: { s: ab.con || 0, m: fmtMod(ab.con), full: "Constitution" },
      INT: { s: ab.int || 0, m: fmtMod(ab.int), full: "Intelligence" },
      WIS: { s: ab.wis || 0, m: fmtMod(ab.wis), full: "Wisdom" },
      CHA: { s: ab.cha || 0, m: fmtMod(ab.cha), full: "Charisma" }
    },
    encumbrance: { weight: enc.weight || 0, max: enc.max || 0 },
    portrait: m.portrait || "",
    effects: m.effects || [],
    inventory: m.inventory || [],
    spells: m.spells || [],
    x: m.x || 0, y: m.y || 0,
    action: m.action || 0, modal: m.modal || 0, facing: m.facing || 0, morale: m.morale || 0,
    skills: m.skills || [],
    skillsNamed: m.skills_named || []
  };
}
function ingest() {
  var s = SNAPSHOT || {};
  D.party = (s.party || []).map(normMember);
  D.enemies = (s.enemies || []).map(function (e, i) {
    return {
      idx: i, id: e.id, name: e.name || ("#" + e.id), x: e.x || 0, y: e.y || 0,
      hp: e.hp || 0, max: e.max_hp || 0, max_hp: e.max_hp || 0
    };
  });
  D.doors = s.doors || [];
  D.containers = s.containers || [];
  if (S.active >= D.party.length) S.active = 0;
  if (S.active < 0) S.active = 0;
}
function caps() { return (SNAPSHOT && SNAPSHOT.capabilities) || {}; }
function canTarget() { return !!(caps().targeting && SNAPSHOT && SNAPSHOT.world_active); }
function areaCode() { return (SNAPSHOT && SNAPSHOT.area) || ""; }
function areaName() { return (SNAPSHOT && SNAPSHOT.area_name) || areaCode() || "No area"; }
function member() { return D.party[Math.min(S.active, D.party.length - 1)] || null; }
function statusOverlayInfo() {
  var s = SNAPSHOT;
  if (!s) return { title: "Waiting for the TV…", sub: "Connecting to the game session." };
  if (s.replay) return { title: "Replay active — companion paused", sub: "The companion resumes when the replay ends." };
  if (!s.ready || s.loading) return { title: "Loading area…", sub: "The TV is loading the next area." };
  if (!s.has_game) return { title: "In the main menu on the TV", sub: "Start or load a game on the TV to continue." };
  if (!D.party.length) return { title: "Waiting for the TV…", sub: "No party data yet." };
  return null;
}
function statusOverlayHTML(info) {
  return '<div class="status-overlay"><div class="status-slab slate brass"><div class="st-orb"></div>'
    + '<div class="st-title">' + esc(info.title) + '</div><div class="st-sub">' + esc(info.sub) + '</div></div></div>';
}
function isUsableItem(it) {
  if (!it) return false;
  if (it.slot >= 11 && it.slot <= 17) return true;
  if (it.slot === 42) return true;
  return /potion|scroll|wand|rod|oil|elixir|flask|vial/i.test((it.name || "") + " " + (it.resref || ""));
}
function itemKey(it) { return it.slot + ":" + it.resref; }
function slotLabel(it) {
  var slot = (it && typeof it === "object") ? it.slot : it;
  if (slot >= 18 && slot <= 41) return "Backpack";
  if (SLOT_NAMES[slot]) return SLOT_NAMES[slot];
  return "Carried";
}
function itemIconUrl(it) { return bamUrl(it.icon || it.resref || "ISTONE", 0); }
var ITEM_TYPE_LABELS = { weapon: "Weapons", armor: "Armor", shield: "Shields", potion: "Potions", scroll: "Scrolls", accessory: "Accessories", other: "Other" };
var ITEM_TYPE_SINGULAR = { weapon: "Weapon", armor: "Armor", shield: "Shield", potion: "Potion", scroll: "Scroll", accessory: "Accessory", other: "Other" };
function itemTypeKey(it) {
  var raw = it && it.item_type ? String(it.item_type).toLowerCase() : "";
  return ITEM_TYPE_LABELS[raw] ? raw : "";
}
function itemCategory(it) {
  var key = itemTypeKey(it);
  if (key) return ITEM_TYPE_LABELS[key];
  var t = ((it.name || "") + " " + (it.resref || "")).toLowerCase();
  if (/potion|elixir|oil|vial|flask/.test(t)) return "Potions";
  if (/scroll/.test(t)) return "Scrolls";
  if (/sword|axe|bow|dagger|mace|staff|spear|hammer|club|flail|blade|arrow|bolt|dart|sling|crossbow/.test(t)) return "Weapons";
  if (/armor|armour|mail|plate|leather|chain|shield|helm|boots|gloves|cloak|belt|gauntlet/.test(t)) return "Armor";
  if (/ring|amulet|necklace|jewel|bag|hold/.test(t)) return "Accessories";
  return "Other";
}
function itemTypeLabel(it) {
  var key = itemTypeKey(it);
  if (key) return ITEM_TYPE_SINGULAR[key];
  var cat = itemCategory(it);
  return cat === "Weapons" ? "Weapon" : (cat === "Potions" ? "Potion" : (cat === "Scrolls" ? "Scroll" : cat));
}
function itemLabel(it) {
  if (!it) return "Unknown item";
  return it.name || itemTypeLabel(it) || "Unknown item";
}
function spellListLabel(list) { return LISTS[list] || ("List " + list); }
function chapterLabel(ch) { return !ch ? "Prologue" : ("Chapter " + ch); }
function isPassive(spell) { return spell.targeted === false; }
function spellsOf(m) { return (m && m.spells) || []; }
function activeSpellLists(m) {
  var seen = {};
  spellsOf(m).forEach(function (sp) { if (!seen[sp.list]) seen[sp.list] = { list: sp.list, count: 0 }; seen[sp.list].count++; });
  return Object.keys(seen).map(function (k) { return seen[k]; }).sort(function (a, b) { return b.count - a.count; });
}
function primarySpellList(m) {
  var lists = activeSpellLists(m);
  return lists.length ? lists[0].list : 0;
}
function ensureSpellState(m) {
  var lists = activeSpellLists(m);
  if (!lists.length) { S.spellSel = null; return; }
  var hasList = lists.some(function (l) { return l.list === S.spellList; });
  if (!hasList) S.spellList = primarySpellList(m);
  var atLevel = spellsOf(m).filter(function (sp) { return sp.list === S.spellList && sp.level + 1 === S.spellLevel; });
  if (!atLevel.length) {
    var levels = spellsOf(m).filter(function (sp) { return sp.list === S.spellList; }).map(function (sp) { return sp.level + 1; });
    S.spellLevel = levels.length ? Math.min.apply(null, levels) : 1;
    atLevel = spellsOf(m).filter(function (sp) { return sp.list === S.spellList && sp.level + 1 === S.spellLevel; });
  }
  if (!S.spellSel || !atLevel.some(function (sp) { return sp.resref === S.spellSel; })) {
    S.spellSel = atLevel.length ? atLevel[0].resref : null;
  }
}
function selectedSpell(m) {
  if (!S.spellSel) return null;
  var found = null;
  spellsOf(m).forEach(function (sp) { if (!found && sp.resref === S.spellSel && sp.list === S.spellList && sp.level + 1 === S.spellLevel) found = sp; });
  return found;
}
function selectedItem(m) {
  var all = equippedItems(m).concat(backpackItems(m));
  if (!all.length) return null;
  var found = null;
  all.forEach(function (it) { if (!found && (S.gearSel === itemKey(it) || S.gearSel === it.resref)) found = it; });
  if (!found) { found = all[0]; S.gearSel = itemKey(found); }
  return found;
}
function equippedItems(m) {
  return (m.inventory || []).filter(function (it) { return !(it.slot >= 18 && it.slot <= 41) && it.slot !== 10; });
}
function backpackItems(m) {
  return (m.inventory || []).filter(function (it) { return it.slot >= 18 && it.slot <= 41; });
}
function hpClass(m) {
  var pct = m.max > 0 ? 100 * m.hp / m.max : 0;
  return pct >= 75 ? "full" : (pct >= 35 ? "wound" : "crit");
}
function hpBar(m) {
  var pct = m.max > 0 ? Math.max(0, Math.min(100, Math.round(100 * m.hp / m.max))) : 0;
  return '<div class="m-hpbar2"><span class="m-hpfill ' + hpClass(m) + '" data-f="hpfill" style="width:' + pct + '%"></span></div>';
}
function effectSig(m) { return (m.effects || []).slice(0, 4).map(function (e) { return (e.icon || "") + ":" + (e.frame || 0); }).join(","); }
function statusIconsHTML(m) {
  return (m.effects || []).slice(0, 4).map(function (e) {
    return '<span class="stat-bezel">' + imgTag(effectUrl(e), "") + '</span>';
  }).join("");
}
function memberCard(m, i, active) {
  var act = active === undefined ? S.active === i : !!active;
  var portrait = m.portrait ? imgTag(bmpUrl(m.portrait), "m-portrait") : "";
  return '<button class="member' + (act ? " active" : "") + '" data-act="member" data-idx="' + i + '" title="Inspect ' + esc(m.full) + '">'
    + '<div class="m-frame">' + imgTag(A.portrait_bay_cell, "mfr") + portrait + '</div>'
    + '<div class="m-info"><div class="m-name" data-f="name">' + esc(m.name) + '</div>'
    + '<div class="m-cls"><span class="m-cls-name" data-f="cls">' + esc(m.cls) + '</span><span class="m-cls-lvl" data-f="lvl">LV ' + m.lvl + '</span></div>'
    + '<div class="m-hptxt num"><span data-f="hp">' + m.hp + '</span> / <span data-f="maxhp">' + m.max + '</span> <small>HP</small></div>'
    + hpBar(m) + '<div class="m-status" data-f="status" data-sig="' + esc(effectSig(m)) + '">' + statusIconsHTML(m) + '</div></div></button>';
}
function stripSubText() {
  var s = SNAPSHOT || {};
  var gt = s.game_time || {};
  var parts = [areaName()];
  var phase = String(gt.phase || "").toUpperCase();
  var hasDay = gt.day !== undefined && gt.day !== null;
  if (phase) parts.push(phase + (hasDay ? " " + gt.day : ""));
  else if (hasDay) parts.push("DAY " + gt.day);
  var explored = exploredPct();
  if (explored !== null) parts.push(explored + "% EXPLORED");
  return parts.filter(function (p) { return p; }).join(" · ");
}
function stripHTML(activeIdx) {
  var dialogOn = !!(SNAPSHOT && SNAPSHOT.dialog_active);
  return '<div class="strip">' + D.party.map(function (m, i) { return memberCard(m, i, activeIdx === undefined ? S.active === i : activeIdx === i); }).join("")
    + '<div class="strip-right"><span class="chip dialog-chip' + (dialogOn ? " on" : "") + '" id="stripDialogChip">Dialog active on TV</span><div class="strip-plaque plaque"><div class="sp1">ICEWIND DALE II</div><div class="sp2" id="stripSub">' + esc(stripSubText()) + '</div><span class="sp-gem" title="Connection healthy"></span></div></div></div>';
}
function exploredPct() {
  var s = SNAPSHOT || {};
  var ms = s.map_size || {};
  if (!ms.w || !ms.h) return null;
  var total = (Math.floor(ms.w / 32) + 1) * (Math.floor(ms.h / 32) + 1);
  if (total <= 0) return null;
  return Math.max(0, Math.min(100, Math.round(100 * (s.explored || 0) / total)));
}
function casterLabel(idx) {
  var i = idx === undefined ? S.active : idx;
  var mm = null;
  D.party.forEach(function (p) { if (!mm && p.idx === i) mm = p; });
  if (!mm) mm = D.party[i] || null;
  return mm ? (mm.full || mm.name || "Party") : "Party";
}
function armMatches(tl, resref, memberIdx) {
  if (!tl || !resref) return false;
  if (tl.resref !== resref) return false;
  if (tl.member === undefined || tl.member === null) return true;
  return Number(tl.member) === Number(memberIdx);
}
function targetingLive() {
  var t = SNAPSHOT && SNAPSHOT.targeting;
  if (t && t.armed) {
    var icon = t.icon || "";
    var kind = /^SP/i.test(icon) ? "Spell" : (/^I/i.test(icon) ? "Item" : "Ability");
    return { kind: kind,
      name: t.name || "Ability", sub: casterLabel(t.member) + " · " + (t.state === 1 ? "ground point" : (t.state === 2 ? "target" : "aim")),
      member: t.member, iconName: icon, iconFrame: 0 };
  }
  if (S.armed) return S.armed;
  return null;
}
function updateBanner() {
  var tb = document.getElementById("tbanner");
  if (!tb) return;
  var a = S.view === "menu" ? null : targetingLive();
  if (!a) {
    if (last.banner !== "") {
      tb.classList.remove("show");
      tb.setAttribute("aria-hidden", "true");
      last.banner = "";
    }
    return;
  }
  var iconUrl = a.iconName ? bamUrl(a.iconName, a.iconFrame || 0) : (a.resref ? bamUrl(a.resref, 0) : "");
  var key = [a.kind || "Spell", a.name || "Ability", a.sub || "", iconUrl].join("|");
  if (key === last.banner) return;
  last.banner = key;
  var ic = document.getElementById("tbIcon");
  if (ic) {
    if (iconUrl) {
      ic.style.display = "";
      if (ic.getAttribute("src") !== iconUrl) ic.setAttribute("src", iconUrl);
    } else {
      ic.style.display = "none";
      ic.removeAttribute("src");
    }
  }
  var kicker = document.getElementById("tbKicker");
  var name = document.getElementById("tbName");
  var sub = document.getElementById("tbSub");
  if (kicker) kicker.textContent = "Targeting armed · " + (a.kind || "Spell");
  if (name) name.textContent = a.name || "Ability";
  if (sub) sub.textContent = a.sub || "";
  tb.classList.add("show");
  tb.removeAttribute("aria-hidden");
}
function dockHTML() {
)HTML" + R"HTML(  var items = [["map", "Map", "nav_map"], ["party", "Party", "nav_party"], ["gear", "Gear", "nav_gear"], ["spells", "Spells", "nav_spells"], ["tactics", "Tactics", "nav_tactics"], ["journal", "Journal", "nav_journal"], ["menu", "Menu", "nav_menu"]];
  return '<nav class="dock" id="dock">' + items.map(function (it) {
    return '<button class="dock-btn' + (S.view === it[0] ? " active" : "") + '" data-act="nav" data-view="' + it[0] + '">'
      + '<span class="dock-socket">' + imgTag(A[it[2]], "") + '</span><span class="dock-label">' + it[1] + '</span></button>';
  }).join("") + '</nav>';
}

// ---- MAP ----
function mapTokenHTML(m, i) {
  var ms = (SNAPSHOT && SNAPSHOT.map_size) || {};
  if (!ms.w || !ms.h) return "";
  var px = Math.max(0, Math.min(100, 100 * m.x / ms.w));
  var py = Math.max(0, Math.min(100, 100 * m.y / ms.h));
  var src = m.portrait ? bmpUrl(m.portrait) : "";
  return '<img class="map-token' + (i === S.active ? " active" : "") + '" data-key="member:' + i + '" data-act="member" data-idx="' + i + '" style="left:' + px.toFixed(2) + '%;top:' + py.toFixed(2) + '%" src="' + esc(src) + '" title="' + esc(m.full) + '" onerror="this.style.visibility=\'hidden\'">';
}
function mapEnemyHTML(e) {
  var ms = (SNAPSHOT && SNAPSHOT.map_size) || {};
  if (!ms.w || !ms.h) return "";
  var px = Math.max(0, Math.min(100, 100 * e.x / ms.w));
  var py = Math.max(0, Math.min(100, 100 * e.y / ms.h));
  return '<button class="map-pin tone-red' + (S.mapSel === "enemy:" + e.idx ? " sel" : "") + '" data-key="enemy:' + e.id + '" data-act="map-enemy" data-idx="' + e.idx + '" style="left:' + px.toFixed(2) + '%;top:' + py.toFixed(2) + '%">'
    + imgTag(A.pin_18, "pin-img") + '<span class="pl">' + esc(e.name) + '</span></button>';
}
function quickItemsHTML(m) {
  var usable = (m.inventory || []).filter(isUsableItem).slice(0, 3);
  if (!usable.length) return '<div class="tiny" style="padding:4px 2px">No quick items in inventory.</div>';
  return usable.map(function (it) {
    var tl = targetingLive();
    var armed = armMatches(tl, it.resref, m.idx);
    return '<button class="qi' + (armed ? " armed" : "") + '" data-act="arm-item" data-idx="' + m.inventory.indexOf(it) + '" data-slot="' + it.slot + '" data-resref="' + esc(it.resref) + '" data-name="' + esc(itemLabel(it)) + '" data-icon="' + esc(it.icon || "") + '">'
      + '<span class="qi-slot">' + imgTag(itemIconUrl(it), "") + '</span>'
      + '<span class="qi-txt"><b>' + esc(itemLabel(it)) + '</b><small>' + esc(slotLabel(it)) + '</small></span>'
      + '<span class="qi-cnt num">×1</span></button>';
  }).join("");
}
function mapHTML() {
  var s = SNAPSHOT || {};
  var m = member();
  var gt = s.game_time || {};
  var explored = exploredPct();
  var mapA = areaCode();
  var mapUrlCur = (S.mapImgArea === mapA && S.mapImgUrl) ? S.mapImgUrl : "";

  var tokenHtml = D.party.map(mapTokenHTML).join("");
  var enemyHtml = D.enemies.map(mapEnemyHTML).join("");
  var calloutTitle = areaName();
  var calloutDesc = D.party.length + " party · " + plural(D.enemies.length, "hostile") + " · " + plural(D.doors.length, "door") + " · " + plural(D.containers.length, "container");
  var calloutKicker = "Area Overview";
  if (S.mapSel && S.mapSel.indexOf("enemy:") === 0) {
    var e = D.enemies[Number(S.mapSel.split(":")[1])];
    if (e) { calloutKicker = "Hostile"; calloutTitle = e.name; calloutDesc = e.hp + " / " + e.max + " HP · (" + e.x + ", " + e.y + ")"; }
  }
  if (S.mapGlobe) {
    calloutKicker = "World Map"; calloutTitle = "Icewind Dale — World Map";
    calloutDesc = "The active area is " + areaName() + " (" + mapA + "). Ten-Towns cling to the shores of Lac Dinneshere, Maer Dualdon and Redwaters beneath the Spine of the World.";
  }
  var spells = spellsOf(m).filter(function (sp) { return sp.castable > 0 && sp.targeted !== false; }).slice(0, 3);
  var quickInner = "";
  if (spells.length) {
    var spellSlots = spells.map(function (sp) {
      var armed = armMatches(targetingLive(), sp.resref, m.idx);
      return '<button class="qs' + (armed ? " armed" : "") + '" data-act="arm-spell" data-list="' + sp.list + '" data-level="' + sp.level + '" data-resref="' + esc(sp.resref) + '" data-name="' + esc(sp.name || sp.resref) + '" data-icon="' + esc(sp.icon || "") + '">'
        + '<div class="qs-slot">' + imgTag(bamUrl(sp.icon || sp.resref, 0), "") + '<span class="qs-cnt num">' + sp.castable + '/' + sp.memorized + '</span></div>'
        + '<div class="qs-lbl">' + esc(sp.name || sp.resref) + '</div></button>';
    }).join("");
    quickInner += '<div class="mq-head"><span class="mq-name">' + esc(m.full) + '<small>Quick Cast · ' + esc(m.cls) + ' ' + m.lvl + '</small></span><span class="tiny">Tap to arm on TV</span></div>'
      + '<div class="mq-slots">' + spellSlots + '</div>';
  } else {
    var weapons = equippedItems(m).filter(function (it) { return it.slot >= 43 || it.slot === 9; }).slice(0, 3);
    if (weapons.length) {
      var weaponSlots = weapons.map(function (it) {
        return '<div class="qs disabled" title="Equipped weapon · quick weapon on TV"><div class="qs-slot">' + imgTag(itemIconUrl(it), "") + '</div><div class="qs-lbl">' + esc(itemLabel(it)) + '</div></div>';
      }).join("");
      quickInner += '<div class="mq-head"><span class="mq-name">' + esc(m.full) + '<small>Quick Weapons · ' + esc(m.cls) + ' ' + m.lvl + '</small></span><span class="tiny">Equipped</span></div>'
        + '<div class="mq-slots">' + weaponSlots + '</div>';
    } else {
      quickInner += '<div class="mq-head"><span class="mq-name">' + esc(m.full) + '<small>' + esc(m.cls) + ' ' + m.lvl + '</small></span><span class="tiny">No castable spells</span></div>';
    }
  }
  quickInner += '<div class="mq-head"><span class="tiny">Quick Items</span><span class="tiny" id="mapEffectsCnt">' + plural(m.effects.length, "active effect") + '</span></div>'
    + '<div class="qi-row">' + quickItemsHTML(m) + '</div>';

  var hour = gt.hour !== undefined ? Number(gt.hour) + ":00" : "";
  var weather = gt.weather ? String(gt.weather) : "Clear";
  weather = weather.charAt(0).toUpperCase() + weather.slice(1);
  var timeLine = "Day " + (gt.day || 0) + (hour ? " · " + hour : "") + " · " + weather;
  var calloutImg = S.mapGlobe ? A.globe_housing : (S.mapSel && S.mapSel.indexOf("enemy:") === 0 ? A.pin_18 : A.world_globe);

  return '<div class="content"><div class="map-grid">'
    + '<div class="map-left">'
    + '<div class="map-title plaque p-jrnl"><div class="mt1">' + esc(areaName()) + '</div><div class="mt2">Area ' + esc(mapA || "—") + ' · ' + esc(s.chapter === undefined ? "—" : chapterLabel(s.chapter)) + '</div></div>'
    + '<div class="map-info slate brass">'
    + '<div><div class="info-k">Chapter</div><div class="info-v"><span id="mapChapterVal">' + (s.chapter === undefined ? "—" : esc(chapterLabel(s.chapter))) + '</span> <small id="mapPausedTag">' + (s.paused ? "· Paused" : "· Live") + '</small></div></div>'
    + '<div><div class="info-k">Explored</div><div class="info-v num"><span id="mapExploredVal">' + (explored === null ? "—" : explored + "%") + '</span> <small>of <span id="mapExploredArea">' + esc(mapA || "—") + '</span></small></div><div class="exp-bar"><div class="exp-fill" id="mapExpFill" style="width:' + (explored === null ? 0 : explored) + '%"></div></div></div>'
    + '<div><div class="info-k">Gold</div><div class="gold-box"><div class="gv num" id="mapGold">' + fmtNum(s.gold || 0) + ' GP</div></div></div>'
    + '<div><div class="info-k">Time &amp; Weather</div><div class="info-v" id="mapTime">' + esc(timeLine) + '</div></div>'
    + '</div>'
    + '<div class="map-cmds">'
    + '<button class="cmd-btn disabled' + (s.paused ? " paused" : "") + '" id="mapPauseBtn" disabled title="Pause on the TV with the pad (START)"><span class="sage-orb">' + imgTag(A.pause_sage_orb, "") + '</span><span class="cmd-txt"><span class="cmd-l" id="mapPauseLabel">' + (s.paused ? "Resume Time" : "Pause Time") + '</span><span class="cmd-s" id="mapPauseSub">' + (s.paused ? "PAUSED · TV PAD START" : "LIVE · TV PAD START") + '</span></span></button>'
    + '<button class="cmd-btn disabled" disabled title="Select all on the TV with the pad quick wheel"><img class="cic" src="' + esc(A.act_select_all) + '" alt=""><span class="cmd-txt"><span class="cmd-l">Select All</span><span class="cmd-s" id="mapSelectSub">' + D.party.length + ' party members · TV pad</span></span></button>'
    + '<button class="cmd-btn disabled" id="mapAiBtn" disabled title="Toggle party AI on the TV with the pad quick wheel"><img class="cic" src="' + esc(A.act_ai) + '" alt=""><span class="cmd-txt"><span class="cmd-l">Party AI</span><span class="cmd-s" id="mapAiSub">' + (s.party_ai ? "ON · TV pad" : "OFF · TV pad") + '</span></span></button>'
    + '<button class="cmd-btn disabled" disabled title="Rest on the TV with the pad quick wheel"><img class="cic" src="' + esc(A.act_rest) + '" alt=""><span class="cmd-txt"><span class="cmd-l">Rest</span><span class="cmd-s">CAMP &amp; HEAL (TV)</span></span></button>'
    + '</div>'
    + '<div class="map-quick slate brass" id="mapQuick">' + quickInner + '</div>'
    + '</div>'
    + '<div class="map-frame"><div class="map-view">'
    + '<div class="map-topbar"><div class="map-chips"><span class="chip" id="mapChipArea">' + esc(mapA || "—") + ' · ' + esc(areaName()) + '</span><span class="chip gold" id="mapChipParty">Party ×' + D.party.length + '</span><span class="chip red" id="mapChipHostiles">Hostiles ×' + D.enemies.length + '</span><span class="chip dialog-chip' + (s.dialog_active ? " on" : "") + '" id="mapDialogChip">Dialog active on TV</span></div>'
    + '<div class="map-ctrls"><button class="map-ctrl" data-act="map-zoom" data-d="in" title="Zoom in">+</button><button class="map-ctrl" data-act="map-zoom" data-d="out" title="Zoom out">−</button><button class="map-ctrl reset" data-act="map-zoom" data-d="reset">Reset</button></div></div>'
    + '<div class="map-canvas"><div class="map-world" id="mapWorld" style="transform:scale(' + S.mapZoom + ');background-image:' + (mapUrlCur ? "url('" + mapUrlCur + "')" : "none") + '"><div class="fog-of-war"></div>' + enemyHtml + tokenHtml + '</div></div>'
    + '<div class="map-callout' + (S.mapCalloutClosed ? " hidden" : "") + '" id="mapCallout"><img class="cc-pin" id="mapCalloutImg" src="' + esc(calloutImg) + '" alt=""><div class="cc-body"><div class="cc-k" id="mapCalloutKicker">' + esc(calloutKicker) + '</div><div class="cc-t" id="mapCalloutTitle">' + esc(calloutTitle) + '</div><div class="cc-d" id="mapCalloutDesc">' + esc(calloutDesc) + '</div></div><button class="cc-close" data-act="map-callout-close" title="Dismiss callout">×</button></div>'
    + '<button class="globe-wrap" data-act="map-globe" title="World Map"><img class="globe-housing" src="' + esc(A.globe_housing) + '" alt=""><span class="globe-plate">WORLD MAP</span></button>'
    + '</div></div>'
    + '</div></div>';
}
)HTML" + R"HTML(function mapDesiredKey() { return areaCode() + ":" + ((SNAPSHOT && SNAPSHOT.explored) || 0); }
function applyMapUrl(url) {
  S.mapImgUrl = url;
  A.ar1000_map = url;
  document.documentElement.style.setProperty("--img_ar1000_map", url ? "url('" + url + "')" : "none");
  var w = document.getElementById("mapWorld");
  if (w) w.style.backgroundImage = url ? "url('" + url + "')" : "none";
}
function resetMapImageForArea(area) {
  if (S.mapImgArea !== area) S.mapZoom = 1;
  S.mapImgArea = area;
  S.mapImgKey = "";
  S.mapImgToken += 1;
  S.mapImgInFlight = false;
  if (S.mapImgTimer) { clearTimeout(S.mapImgTimer); S.mapImgTimer = null; }
  S.mapWanted = null;
  applyMapUrl("");
}
function scheduleMapPreload(minWait) {
  if (S.mapImgTimer || S.mapImgInFlight) return;
  var w = S.mapWanted;
  if (!w || w.area !== areaCode() || w.key === S.mapImgKey) return;
  var now = Date.now();
  var wait = S.mapImgUrl ? Math.max(0, 450 - (now - S.mapImgLastReq)) : 0;
  if (minWait && minWait > wait) wait = minWait;
  if (wait <= 0) { startMapPreload(); return; }
  S.mapImgTimer = setTimeout(function () {
    S.mapImgTimer = null;
    startMapPreload();
  }, wait);
}
function startMapPreload() {
  if (S.mapImgInFlight) return;
  var w = S.mapWanted;
  if (!w || w.area !== areaCode() || w.key === S.mapImgKey) return;
  var now = Date.now();
  if (S.mapImgUrl && now - S.mapImgLastReq < 450) {
    scheduleMapPreload(450 - (now - S.mapImgLastReq));
    return;
  }
  S.mapImgLastReq = now;
  var token = ++S.mapImgToken;
  S.mapImgInFlight = true;
  var pre = new Image();
  function commit() {
    if (token !== S.mapImgToken) return;
    S.mapImgInFlight = false;
    if (w.area !== areaCode()) { scheduleMapPreload(0); return; }
    S.mapImgArea = w.area;
    S.mapImgKey = w.key;
    applyMapUrl(w.url);
    var cur = S.mapWanted;
    if (cur && cur.area === areaCode() && cur.key !== S.mapImgKey)
      scheduleMapPreload(0);
  }
  pre.onload = function () {
    if (token !== S.mapImgToken) return;
    if (typeof pre.decode === "function") {
      try { pre.decode().then(commit, commit); } catch (e) { commit(); }
    } else { commit(); }
  };
  pre.onerror = function () {
    if (token !== S.mapImgToken) return;
    S.mapImgInFlight = false;
  };
  pre.src = w.url;
}
function requestMapImage(area, explored) {
  if (!area) return;
  if (S.mapImgArea !== area) resetMapImageForArea(area);
  var key = area + ":" + (Number(explored) || 0);
  S.mapWanted = { area: area, key: key, url: mapUrl(area, explored) };
  if (S.mapImgKey === key || S.mapImgInFlight) return;
  scheduleMapPreload(0);
}
)HTML" + R"HTML(function syncMapView() {
  var s = SNAPSHOT || {};
  var m = member();
  var ms = s.map_size || {};
  var gt = s.game_time || {};
  var mapA = areaCode();
  var explored = exploredPct();
  requestMapImage(mapA, s.explored || 0);
  var world = document.getElementById("mapWorld");
  if (!world) return;
  var tf = "scale(" + S.mapZoom + ")";
  if (world.style.transform !== tf) world.style.transform = tf;

  // Party tokens: reuse the same DOM + portrait <img> nodes, move by style.
  var tokenMap = {};
  world.querySelectorAll(".map-token").forEach(function (el) { tokenMap[el.getAttribute("data-key")] = el; });
  for (var i = 0; i < D.party.length; i++) {
    var mm = D.party[i];
    var key = "member:" + i;
    var el = tokenMap[key];
    if (!el) {
      el = htmlToEl(mapTokenHTML(mm, i));
      if (el) world.appendChild(el);
    }
    if (!el) continue;
    delete tokenMap[key];
    var px = ms.w && ms.h ? Math.max(0, Math.min(100, 100 * mm.x / ms.w)) : 0;
    var py = ms.w && ms.h ? Math.max(0, Math.min(100, 100 * mm.y / ms.h)) : 0;
    el.style.left = px.toFixed(2) + "%";
    el.style.top = py.toFixed(2) + "%";
    el.classList.toggle("active", i === S.active);
    el.setAttribute("title", mm.full);
    var src = mm.portrait ? bmpUrl(mm.portrait) : "";
    if (src && (el.getAttribute("src") || "") !== src) el.setAttribute("src", src);
  }
  for (var tk in tokenMap) { if (tk.indexOf("member:") === 0) tokenMap[tk].remove(); }

  // Enemy pins: keyed incremental create/update/remove; existing pins keep
  // their <img> node untouched while only position/label/selection move.
  var pinMap = {};
  world.querySelectorAll(".map-pin[data-key]").forEach(function (el) { pinMap[el.getAttribute("data-key")] = el; });
  var keep = {};
  for (var ei = 0; ei < D.enemies.length; ei++) {
    var e = D.enemies[ei];
    var ek = "enemy:" + e.id;
    keep[ek] = true;
    var pin = pinMap[ek];
    if (!pin) {
      pin = htmlToEl(mapEnemyHTML(e));
      if (pin) world.appendChild(pin);
    }
    if (!pin) continue;
    var epx = ms.w && ms.h ? Math.max(0, Math.min(100, 100 * e.x / ms.w)) : 0;
    var epy = ms.w && ms.h ? Math.max(0, Math.min(100, 100 * e.y / ms.h)) : 0;
    pin.style.left = epx.toFixed(2) + "%";
    pin.style.top = epy.toFixed(2) + "%";
    pin.setAttribute("data-idx", String(e.idx));
    pin.classList.toggle("sel", S.mapSel === "enemy:" + e.idx);
    var pl = pin.querySelector(".pl");
    if (pl && pl.textContent !== e.name) pl.textContent = e.name;
  }
  for (var pk in pinMap) { if (!keep[pk]) pinMap[pk].remove(); }

  // Live text / bars in place (no <img> or layout rebuilds).
  setText("mapChapterVal", s.chapter === undefined ? "—" : chapterLabel(s.chapter));
  setText("mapPausedTag", s.paused ? "· Paused" : "· Live");
  setText("mapExploredVal", explored === null ? "—" : explored + "%");
  setText("mapExploredArea", mapA || "—");
  var fill = document.getElementById("mapExpFill");
  if (fill) fill.style.width = (explored === null ? 0 : explored) + "%";
  setText("mapGold", fmtNum(s.gold || 0) + " GP");
  var hour = gt.hour !== undefined ? Number(gt.hour) + ":00" : "";
  var weather = gt.weather ? String(gt.weather) : "Clear";
  weather = weather.charAt(0).toUpperCase() + weather.slice(1);
  setText("mapTime", "Day " + (gt.day || 0) + (hour ? " · " + hour : "") + " · " + weather);
  var pb = document.getElementById("mapPauseBtn");
  if (pb) pb.classList.toggle("paused", !!s.paused);
  setText("mapPauseLabel", s.paused ? "Resume Time" : "Pause Time");
  setText("mapPauseSub", s.paused ? "PAUSED · TV PAD START" : "LIVE · TV PAD START");
  setText("mapAiSub", s.party_ai ? "ON · TV pad" : "OFF · TV pad");
  setText("mapSelectSub", D.party.length + " party members · TV pad");
  setText("mapEffectsCnt", plural(m.effects.length, "active effect"));
  setText("mapChipArea", (mapA || "—") + " · " + areaName());
  setText("mapChipParty", "Party ×" + D.party.length);
  setText("mapChipHostiles", "Hostiles ×" + D.enemies.length);
  var dchip = document.getElementById("mapDialogChip");
  if (dchip) dchip.classList.toggle("on", !!s.dialog_active);
  var tl = targetingLive();
  var quick = document.getElementById("mapQuick");
  if (quick) {
    quick.querySelectorAll(".qs[data-act='arm-spell']").forEach(function (el) {
      el.classList.toggle("armed", armMatches(tl, el.getAttribute("data-resref"), m.idx));
    });
    quick.querySelectorAll(".qi").forEach(function (el) {
      el.classList.toggle("armed", armMatches(tl, el.getAttribute("data-resref"), m.idx));
    });
  }

)HTML" + R"HTML(  // Callout content (Area Overview / Hostile / World Map).
  var calloutKicker = "Area Overview";
  var calloutTitle = areaName();
  var calloutDesc = D.party.length + " party · " + plural(D.enemies.length, "hostile") + " · " + plural(D.doors.length, "door") + " · " + plural(D.containers.length, "container");
  var calloutImg = A.world_globe;
  if (S.mapSel && S.mapSel.indexOf("enemy:") === 0) {
    var e2 = D.enemies[Number(S.mapSel.split(":")[1])];
    if (e2) { calloutKicker = "Hostile"; calloutTitle = e2.name; calloutDesc = e2.hp + " / " + e2.max + " HP · (" + e2.x + ", " + e2.y + ")"; calloutImg = A.pin_18; }
  }
  if (S.mapGlobe) {
    calloutKicker = "World Map"; calloutTitle = "Icewind Dale — World Map"; calloutImg = A.globe_housing;
    calloutDesc = "The active area is " + areaName() + " (" + mapA + "). Ten-Towns cling to the shores of Lac Dinneshere, Maer Dualdon and Redwaters beneath the Spine of the World.";
  }
  setText("mapCalloutKicker", calloutKicker);
  setText("mapCalloutTitle", calloutTitle);
  setText("mapCalloutDesc", calloutDesc);
  var ccImg = document.getElementById("mapCalloutImg");
  if (ccImg && calloutImg && ccImg.getAttribute("src") !== calloutImg) ccImg.setAttribute("src", calloutImg);
  var callout = document.getElementById("mapCallout");
  if (callout) callout.classList.toggle("hidden", !!S.mapCalloutClosed);
}
)HTML" + R"HTML(function mapMemberSig(m) {
  return [m.idx, m.id, m.full, m.cls, m.lvl, m.portrait,
    (m.spells || []).map(function (sp) { return [sp.list, sp.level, sp.resref, sp.name, sp.icon, sp.castable, sp.memorized, sp.targeted].join("/"); }).join(","),
    (m.inventory || []).map(function (it) { return [it.slot, it.resref, it.name, it.icon].join("/"); }).join(","),
    (m.effects || []).length].join("|");
}
function mapFp() {
  var s = SNAPSHOT || {};
  var ms = s.map_size || {};
  return [areaCode(), areaName(), s.chapter, ms.w, ms.h, S.active, mapMemberSig(member()),
    D.party.map(function (p) { return [p.idx, p.id, p.full, p.portrait].join("/"); }).join(",")].join("~");
}

// ---- PARTY ----
function xpProgress(m) {
  var lvl = Math.max(1, Math.min(20, m.lvl || 1));
  var cur = XP_TABLE[lvl - 1] || 0;
  var next = XP_TABLE[lvl] || cur + 1000;
  var pct = next > cur ? Math.max(0, Math.min(100, Math.round(100 * (m.xp - cur) / (next - cur)))) : 0;
  return { pct: pct, next: next };
}
function ledgerHTML(m) {
  if (S.partyTab === "Skills") {
    var rows = [];
    var named = m.skillsNamed || [];
    if (named.length) {
      for (var n = 0; n < named.length; n++) {
        var row = named[n] || {};
        var nv = row.value || 0;
        if (nv) rows.push([row.name || ("Skill " + n), nv]);
      }
    } else {
      for (var i = 0; i < (m.skills || []).length; i++) {
        var v = m.skills[i];
        if (v) rows.push(["Skill " + i, v]);
      }
    }
    if (!rows.length) return '<h3>Skills</h3><div class="jr-empty">No trained skills.</div>';
    return '<h3>Skills</h3>' + rows.slice(0, 24).map(function (r) {
      return '<div class="led-row"><span class="lk">' + esc(r[0]) + '</span><span class="lv num">' + (r[1] > 0 ? "+" : "") + r[1] + '</span></div>';
    }).join("");
  }
  if (S.partyTab === "Details") {
    var enc = m.encumbrance;
    return '<h3>Character Details</h3>'
      + '<div class="led-row"><span class="lk">Race</span><span class="lv">' + esc(m.race) + '</span></div>'
      + '<div class="led-row"><span class="lk">Class</span><span class="lv">' + esc(m.cls) + ' ' + m.lvl + '</span></div>'
      + '<div class="led-row"><span class="lk">Encumbrance</span><span class="lv num">' + enc.weight + ' / ' + enc.max + ' lb</span></div>'
      + '<div class="led-row"><span class="lk">XP</span><span class="lv num">' + fmtNum(m.xp) + '</span></div>'
      + '<div class="led-row"><span class="lk">Next Level</span><span class="lv num">' + fmtNum(xpProgress(m).next) + ' XP</span></div>';
  }
  var ab = m.abilities;
  var effects = m.effects || [];
  var effectRows = effects.length ? effects.map(function (e) {
    var name = e.name || "Effect";
    var hint = EFFECT_HINTS[name] || "Active";
    return '<div class="led-row"><span class="lk">' + esc(name) + '</span><span class="lv eff-hint">' + esc(hint) + '</span></div>';
  }).join("") : '<div class="led-row"><span class="lk">None</span><span class="lv eff-hint">—</span></div>';
  return '<h3>Combat Breakdown</h3>'
    + '<h3 style="margin-top:0">Saving Throws</h3>'
    + '<div class="led-row"><span class="lk">Fortitude</span><span class="lv num">' + fmtSigned(m.saves.fort) + '</span></div>'
    + '<div class="led-row"><span class="lk">Reflex</span><span class="lv num">' + fmtSigned(m.saves.ref) + '</span></div>'
    + '<div class="led-row"><span class="lk">Will</span><span class="lv num">' + fmtSigned(m.saves.will) + '</span></div>'
    + '<h3 style="margin-top:12px">Abilities</h3>'
    + '<div class="led-row"><span class="lk">Strength</span><span class="lv num">' + ab.STR.s + ' (' + ab.STR.m + ')</span></div>'
    + '<div class="led-row"><span class="lk">Dexterity</span><span class="lv num">' + ab.DEX.s + ' (' + ab.DEX.m + ')</span></div>'
    + '<div class="led-row"><span class="lk">Constitution</span><span class="lv num">' + ab.CON.s + ' (' + ab.CON.m + ')</span></div>'
    + '<div class="led-row"><span class="lk">Intelligence</span><span class="lv num">' + ab.INT.s + ' (' + ab.INT.m + ')</span></div>'
    + '<div class="led-row"><span class="lk">Wisdom</span><span class="lv num">' + ab.WIS.s + ' (' + ab.WIS.m + ')</span></div>'
    + '<div class="led-row"><span class="lk">Charisma</span><span class="lv num">' + ab.CHA.s + ' (' + ab.CHA.m + ')</span></div>'
    + '<h3 style="margin-top:12px">Active Effects</h3>'
    + effectRows;
}
function partyHTML() {
  var m = member();
  var ab = m.abilities;
  var abilRows = ["STR", "DEX", "CON", "INT", "WIS", "CHA"].map(function (k) {
    var a = ab[k];
    return '<div class="stat-cell abil"><div><span class="ab-n">' + k + '</span><span class="ab-s">' + a.full + '</span></div></div>'
      + '<div class="stat-cell"><span class="ab-v num">' + a.s + '</span></div>'
      + '<div class="stat-cell"><span class="ab-m num">' + a.m + '</span></div>';
  }).join("");
  var xp = xpProgress(m);
  var pct = m.max > 0 ? Math.max(0, Math.min(100, Math.round(100 * m.hp / m.max))) : 0;
  var tabs = ["Combat", "Skills", "Details"];
  var effects = (m.effects || []).map(function (e) {
    return '<div class="pu-eff"><span>' + esc(e.name || "Effect") + '</span></div>';
  }).join("") || '<div class="pu-eff"><span>No active effects</span></div>';
  var portrait = m.portrait ? imgTag(bmpUrl(m.portrait), "bigp") : imgTag(A.stone_medallion, "bigp");
  return '<div class="content"><div class="party-grid">'
    + '<div class="party-left">'
    + '<div class="party-name plaque"><span class="pn1">' + esc(m.full) + '</span><span class="pn2">' + esc(m.cls) + ' · Level ' + m.lvl + '</span></div>'
    + '<div class="party-idrow">'
    + '<div class="portrait-well slate brass"><div class="portrait-frame">' + portrait + '</div><div class="pu-effects">' + effects + '</div></div>'
    + '<div class="identity">'
    + '<div class="id-grid">'
    + '<div class="id-card"><div class="ik">Race</div><div class="iv">' + esc(m.race) + '</div></div>'
    + '<div class="id-card"><div class="ik">Class &amp; Level</div><div class="iv">' + esc(m.cls) + ' ' + m.lvl + '</div></div>'
    + '<div class="id-card"><div class="ik">Armor Class</div><div class="iv num">' + m.ac + '</div></div>'
    + '<div class="id-card"><div class="ik">Base Attack</div><div class="iv num">' + fmtSigned(m.bab) + '</div></div>'
    + '<div class="id-card"><div class="ik">Encumbrance</div><div class="iv num">' + m.encumbrance.weight + ' / ' + m.encumbrance.max + ' lb</div></div>'
    + '<div class="id-card"><div class="ik">Gold</div><div class="iv num">' + fmtNum(SNAPSHOT && SNAPSHOT.gold || 0) + ' GP</div></div>'
    + '</div>'
    + '<div class="xp-card slate"><div class="xp-top"><span class="xt">Experience</span><span class="xv num">' + xp.pct + '% · ' + fmtNum(Math.max(0, xp.next - m.xp)) + ' XP to next</span></div><div class="hp-bar"><div class="xp-fill" style="width:' + xp.pct + '%"></div></div></div>'
    + '<div class="hp-card slate"><div class="hp-top"><span class="tiny">Hit Points</span><span class="hp-big num">' + m.hp + ' <small>/ ' + m.max + '</small></span></div><div class="hp-bar"><div class="hp-fill ' + hpClass(m) + '" style="width:' + pct + '%"></div></div></div>'
    + '</div></div>'
    + '<div class="party-bottom">'
    + '<div class="sum-card slate brass"><div class="sv num">' + m.ac + '</div><div class="sk">Armor Class</div><div class="ss">Total AC</div></div>'
    + '<div class="sum-card slate brass"><div class="sv num">' + fmtSigned(m.bab) + '</div><div class="sk">BAB</div><div class="ss">Level ' + m.lvl + '</div></div>'
    + '<div class="sum-card slate brass"><div class="sv num">' + fmtSigned(m.saves.fort) + '</div><div class="sk">Fortitude</div><div class="ss">Con ' + ab.CON.m + '</div></div>'
    + '<div class="sum-card slate brass"><div class="sv num">' + fmtSigned(m.saves.ref) + '</div><div class="sk">Reflex</div><div class="ss">Dex ' + ab.DEX.m + '</div></div>'
    + '<div class="sum-card slate brass"><div class="sv num">' + fmtSigned(m.saves.will) + '</div><div class="sk">Will</div><div class="ss">Wis ' + ab.WIS.m + '</div></div>'
    + '</div>'
    + '</div>'
    + '<div class="party-mid">'
    + '<div class="ability-head plaque"><span class="ct">Ability Scores</span><span class="cs">' + esc(m.race) + ' ' + esc(m.cls) + '</span></div>'
    + '<div class="stat-grid">' + abilRows + '</div>'
    + '</div>'
    + '<div class="party-right">'
    + '<div class="subtabs">' + tabs.map(function (t) {
      return '<button class="subtab' + (S.partyTab === t ? " active" : "") + '" data-act="party-tab" data-tab="' + t + '">' + t + '</button>';
    }).join("") + '</div>'
    + '<div class="ledger slate brass" data-keep="ledger">' + ledgerHTML(m) + '</div>'
    + '</div>'
    + '</div></div>';
}

// ---- GEAR ----
function gearHTML() {
  var m = member();
  var s = SNAPSHOT || {};
  var equipped = equippedItems(m);
  var backup = backpackItems(m);
  function findSlot(slot) {
    for (var i = 0; i < equipped.length; i++) if (equipped[i].slot === slot) return equipped[i];
    return null;
  }
  var fixedSlots = [[6, "Head"], [0, "Neck"], [1, "Armor"], [43, "Main Hand"], [9, "Off Hand"], [7, "Ring I"], [8, "Ring II"], [4, "Cloak"], [2, "Belt"], [5, "Gloves"], [3, "Boots"], [15, "Quick Item"]];
  var used = {};
  var rows = fixedSlots.map(function (pair) {
    var slot = pair[0], label = pair[1];
    var it = null;
    if (slot === 43) {
      var handSlots = [43, 45, 47, 49];
      for (var h = 0; h < handSlots.length; h++) { if (!it) { var found = findSlot(handSlots[h]); if (found) { it = found; used[itemKey(found)] = true; } } }
    } else if (slot === 9) {
      var offSlots = [9, 44, 46, 48, 50];
      for (var o = 0; o < offSlots.length; o++) { if (!it) { var off = findSlot(offSlots[o]); if (off) { it = off; used[itemKey(off)] = true; } } }
    } else {
      it = findSlot(slot);
      if (it) used[itemKey(it)] = true;
    }
    if (!it) return '<div class="equip-row empty" title="' + esc(label) + ' slot is empty"><div class="equip-slot"></div><span class="slot-name">' + esc(label) + '</span><span class="item-name dim">— Empty slot —</span></div>';
    var sel = S.gearSel === itemKey(it);
    return '<button class="equip-row' + (sel ? " sel" : "") + '" style="width:100%;text-align:left" data-act="select-item" data-key="' + esc(itemKey(it)) + '"><div class="equip-slot">' + imgTag(itemIconUrl(it), "") + '</div><span class="slot-name">' + esc(label) + '</span><span class="item-name">' + esc(itemLabel(it)) + '</span><span class="rarity-dot" style="color:#c9b991;background:#c9b991"></span></button>';
  }).join("");
  equipped.forEach(function (it) {
    if (used[itemKey(it)]) return;
    var sel = S.gearSel === itemKey(it);
    rows += '<button class="equip-row' + (sel ? " sel" : "") + '" style="width:100%;text-align:left" data-act="select-item" data-key="' + esc(itemKey(it)) + '"><div class="equip-slot">' + imgTag(itemIconUrl(it), "") + '</div><span class="slot-name">' + esc(slotLabel(it)) + '</span><span class="item-name">' + esc(itemLabel(it)) + '</span><span class="rarity-dot" style="color:#c9b991;background:#c9b991"></span></button>';
  });

  var filters = ["All", "Weapons", "Armor", "Shields", "Accessories", "Potions", "Scrolls"];
  var chips = filters.map(function (f) {
    return '<button class="chip-btn' + (S.gearFilter === f ? " active" : "") + '" data-act="gear-filter" data-filter="' + f + '">' + f + '</button>';
  }).join("");
  var bag = backup.filter(function (it) { return S.gearFilter === "All" || itemCategory(it) === S.gearFilter; });
  var cells = [];
  bag.slice(0, 24).forEach(function (it) {
    var sel = S.gearSel === itemKey(it);
    cells.push('<button class="bag-slot' + (sel ? " sel" : "") + '" data-act="select-item" data-key="' + esc(itemKey(it)) + '">' + imgTag(itemIconUrl(it), "") + '</button>');
  });
  while (cells.length < 24) cells.push('<div class="bag-slot empty"></div>');

  var selItem = selectedItem(m);
  var detail = "";
  if (selItem) {
    var enc = m.encumbrance;
    var usable = isUsableItem(selItem);
    var chargesLine = (selItem.charges || 0) > 0 ? '<div class="stat-line"><span class="sk">Charges</span><span class="sv num">' + selItem.charges + '</span></div>' : '';
    var stats = '<div class="stat-line"><span class="sk">Slot</span><span class="sv">' + esc(slotLabel(selItem)) + '</span></div>'
      + '<div class="stat-line"><span class="sk">Type</span><span class="sv">' + esc(itemTypeLabel(selItem)) + '</span></div>'
      + '<div class="stat-line"><span class="sk">Weight</span><span class="sv num">' + (selItem.weight || 0) + ' lb</span></div>'
      + '<div class="stat-line"><span class="sk">Value</span><span class="sv num">' + fmtNum(selItem.value || 0) + ' GP</span></div>'
      + chargesLine
      + '<div class="stat-line"><span class="sk">Carried by</span><span class="sv">' + esc(m.full) + '</span></div>'
      + '<div class="stat-line"><span class="sk">Carry Load</span><span class="sv num">' + enc.weight + ' / ' + enc.max + ' lb</span></div>';
    detail = '<div class="detail-head plaque p-wide"><span class="dsec">Details</span><span class="dname">' + esc(itemLabel(selItem)) + '</span><span class="chip gold">' + esc(itemCategory(selItem)) + '</span></div>'
      + '<div class="detail-body slate brass">'
      + '<div class="detail-top"><div class="detail-icon">' + imgTag(itemIconUrl(selItem), "") + '</div><div class="stat-list">' + stats + '</div></div>'
      + '<div class="compare-box"><div class="cb-h">' + (usable ? "Quick item · ready for targeting" : "Equipment · carried by " + esc(m.full)) + '</div><div class="cmp-line"><span class="ck">' + (usable ? "Use it from the Targeting Banner" : "Equipment changes happen on the TV") + '</span></div></div>'
      + '<div class="lore">' + esc(itemLabel(selItem)) + ' — carried by ' + esc(m.full) + ' (' + esc(m.cls) + ' ' + m.lvl + ').</div>'
      + '<div class="gear-extra"><div class="enc-impact"><div class="ei-h"><span class="ei-k">Party member encumbrance</span><span class="ei-v">' + enc.weight + ' / <b>' + enc.max + ' lb</b></span></div>'
)HTML" + R"HTML(      + '<div class="enc-bar"><div class="enc-fill' + (enc.max > 0 && enc.weight > enc.max ? " heavy" : "") + '" style="width:' + (enc.max > 0 ? Math.min(100, Math.round(100 * enc.weight / enc.max)) : 0) + '%"></div></div>'
      + '<div class="ei-note">' + (usable ? "Usable item — use it on the TV with the Targeting Banner." : "Equipment — manage it on the TV.") + '</div></div></div>'
      + '<div class="detail-actions"><button class="btn btn-lrg" disabled title="Equip on the TV">Equip</button>'
      + (usable && canTarget() ? '<button class="btn btn-lrg focus" data-act="arm-item-detail" data-slot="' + selItem.slot + '" data-resref="' + esc(selItem.resref) + '" data-name="' + esc(itemLabel(selItem)) + '" data-icon="' + esc(selItem.icon || "") + '">Use on TV</button>'
        : '<button class="btn btn-lrg" disabled title="' + (usable ? "Targeting is not available on this screen" : "This item cannot be used for targeting") + '">' + (usable ? "Use on TV" : "Not usable here") + '</button>')
      + '</div></div>';
  } else {
    detail = '<div class="detail-head plaque p-wide"><span class="dsec">Details</span><span class="dname">No items</span><span class="chip">—</span></div><div class="detail-body slate brass"><div class="jr-empty" style="margin:auto">No inventory items carried by this member.</div></div>';
  }
  var enc = m.encumbrance;
  var encPct = enc.max > 0 ? Math.min(100, Math.round(100 * enc.weight / enc.max)) : 0;
  return '<div class="content"><div class="gear-grid">'
    + '<div class="gear-left">'
    + '<div class="gear-plaque plaque p-jrnl"><span class="gt">Equipped</span><span class="gs">' + esc(m.full) + '</span></div>'
    + '<div class="equip-list" data-keep="equip">' + rows + '</div>'
    + '<div class="gear-footer slate brass"><div class="enc-wrap"><div class="info-k">Encumbrance · ' + enc.weight + ' / ' + enc.max + ' lb</div><div class="enc-bar"><div class="enc-fill" style="width:' + encPct + '%"></div></div><div class="tiny">' + (enc.weight > enc.max ? "Over limit" : (enc.max > 0 && enc.weight > enc.max * 0.8 ? "Medium load" : "Light load")) + '</div></div>'
    + '<div class="gold-box"><div class="gv num">' + fmtNum(s.gold || 0) + ' GP</div></div></div>'
    + '</div>'
    + '<div class="gear-mid">'
    + '<div class="backpack-head plaque p-jrnl"><span class="gt">Backpack</span><span class="gs">' + plural(bag.length, "item") + ' · ' + backup.length + ' in pack</span></div>'
    + '<div class="filter-row">' + chips + '</div>'
    + '<div class="backpack-grid slate brass">' + cells.join("") + '</div>'
    + '</div>'
    + '<div class="gear-right">' + detail + '</div>'
    + '</div></div>';
}

// ---- SPELLS ----
function spellsHTML() {
  var m = member();
  ensureSpellState(m);
  var casters = D.party.filter(function (p) { return spellsOf(p).length > 0; });
  if (!spellsOf(m).length && casters.length) {
    S.active = casters[0].idx; m = member(); ensureSpellState(m);
  }
  var casterBtns = (casters.length ? casters : [m]).map(function (p) {
    return '<button class="caster-btn' + (p.idx === S.active ? " active" : "") + '" data-act="spell-caster" data-member="' + p.idx + '">' + esc(p.name) + ' · ' + esc(p.cls) + ' ' + p.lvl + '</button>';
  }).join("");
  var lists = activeSpellLists(m);
  var bookTabs = lists.length > 1 ? '<div class="book-tabs">' + lists.map(function (l) {
    return '<button class="book-tab' + (S.spellList === l.list ? " active" : "") + '" data-act="spell-list" data-list="' + l.list + '">' + esc(spellListLabel(l.list)) + '</button>';
  }).join("") + '</div>' : "";
  var pills = [1, 2, 3, 4, 5, 6, 7, 8, 9].map(function (lvl) {
    var at = spellsOf(m).filter(function (sp) { return sp.list === S.spellList && sp.level + 1 === lvl; });
    var has = at.length > 0;
    var total = at.reduce(function (a, sp) { return a + (sp.memorized || 0); }, 0);
    var left = at.reduce(function (a, sp) { return a + (sp.castable || 0); }, 0);
    var active = S.spellLevel === lvl && has;
    return '<div class="lvl-cell' + (active ? " active" : "") + (has ? "" : " empty") + '">'
      + '<button class="lvl-pill' + (has ? "" : " empty") + '" data-act="spell-level" data-lvl="' + lvl + '" style="background-image:var(--img_oval_lvl_' + lvl + ')"></button>'
      + (has && total > 0 ? '<span class="lvl-cnt num">' + left + '/' + total + '</span>' : (has ? '<span class="lvl-cnt num">' + at.length + '</span>' : ''))
      + '</div>';
  }).join("");
  var atLevel = spellsOf(m).filter(function (sp) { return sp.list === S.spellList && sp.level + 1 === S.spellLevel; });
  var prepared = atLevel.filter(function (sp) { return (sp.memorized || 0) > 0 || (sp.castable || 0) > 0; });
  var slots = "";
  if (!prepared.length) {
    slots = '<div class="ready-empty">No spells of this level are prepared.<br>Choose another oval level button above.</div>';
  } else {
    slots = prepared.slice(0, 9).map(function (sp, idx) {
      var shape = "slot_square";
      var sel = S.spellSel === sp.resref;
      var armed = armMatches(targetingLive(), sp.resref, m.idx);
      return '<button class="ready-cell' + (sel ? " sel" : "") + (armed ? " armed" : "") + '" data-act="select-spell" data-resref="' + esc(sp.resref) + '" data-icon="' + esc(sp.icon || "") + '">'
        + '<div class="ready-slot" style="background-image:var(--img_' + shape + ')">' + imgTag(bamUrl(sp.icon || sp.resref, 0), "") + '<span class="ready-cnt num">' + (sp.castable || 0) + '/' + (sp.memorized || 0) + '</span></div>'
        + '<div class="ready-name">' + esc(sp.name || sp.resref) + '</div></button>';
    }).join("");
  }
  var knownRows = atLevel.length ? atLevel.map(function (sp) {
    var sel = S.spellSel === sp.resref;
    var armed = armMatches(targetingLive(), sp.resref, m.idx);
    var passive = isPassive(sp);
    return '<button class="known-row' + (sel ? " sel" : "") + (armed ? " armed" : "") + '" data-act="select-spell" data-resref="' + esc(sp.resref) + '" data-icon="' + esc(sp.icon || "") + '">'
      + imgTag(bamUrl(sp.icon || sp.resref, 0), "known-ic")
      + '<div class="known-txt"><div class="known-name">' + esc(sp.name || sp.resref) + '</div><div class="known-meta">' + esc(spellListLabel(sp.list)) + ' ' + (sp.level + 1) + ' · ' + (passive ? "Self / Passive" : "Targeted") + '</div></div>'
      + '<div class="known-tags"><span class="chip">' + (passive ? "passive" : "target") + '</span>' + (armed ? '<span class="chip gold">Armed</span>' : '') + '</div></button>';
  }).join("") : '<div class="ready-empty">No spells known at this level.</div>';
  var sel = selectedSpell(m);
  var detail = "";
  if (sel) {
    var armed = armMatches(targetingLive(), sel.resref, m.idx);
    var passive = isPassive(sel);
    var descText = String(sel.desc || "").replace(/\s+/g, " ").trim();
    var hintText = passive ? 'This spell is self-only or passive: it is listed for reference and cannot be armed on TV.' : 'Arm this spell for the TV targeting handoff. Press (A) on the pad to cast at the target, (B) to cancel.';
    var statusText = passive ? "Self only" : ((sel.castable || 0) > 0 ? "Ready to cast" : "No slots left");
    detail = '<div class="detail-head spell-head plaque p-wide"><span class="dname">' + esc(sel.name || sel.resref) + '</span><span style="display:flex;gap:6px;align-items:center">' + (armed ? '<span class="chip gold">ARMED</span>' : '') + '<span class="chip gold">' + esc(spellListLabel(sel.list)) + ' ' + (sel.level + 1) + '</span></span></div>'
      + '<div class="spell-body slate brass">'
      + '<div class="spell-top"><div class="spell-icon-slot">' + imgTag(bamUrl(sel.icon || sel.resref, 0), "") + '</div>'
      + '<div class="spell-facts">'
      + '<div class="fact"><div class="fk">Book</div><div class="fv">' + esc(spellListLabel(sel.list)) + '</div></div>'
      + '<div class="fact"><div class="fk">Level</div><div class="fv">' + (sel.level + 1) + '</div></div>'
      + '<div class="fact"><div class="fk">Memorized</div><div class="fv">' + (sel.memorized || 0) + '</div></div>'
      + '<div class="fact"><div class="fk">Castable</div><div class="fv">' + (sel.castable || 0) + '</div></div>'
      + '<div class="fact"><div class="fk">Targeting</div><div class="fv">' + (passive ? "Self / Passive" : "Targeted") + '</div></div>'
      + '<div class="fact"><div class="fk">Status</div><div class="fv">' + esc(statusText) + '</div></div>'
      + '</div></div>'
      + '<div class="spell-desc">' + (descText ? '<p style="margin:0 0 12px">' + esc(descText) + '</p><div class="spell-hint" style="text-align:left">' + hintText + '</div>' : hintText) + '</div>'
      + '<div class="spell-actions">'
      + (passive ? '<button class="btn btn-lrg" disabled title="Passive spell — no TV target">Passive · Info only</button>'
        : (canTarget() ? '<button class="btn btn-lrg focus" data-act="arm-spell-detail" data-list="' + sel.list + '" data-level="' + sel.level + '" data-resref="' + esc(sel.resref) + '" data-name="' + esc(sel.name || sel.resref) + '" data-icon="' + esc(sel.icon || "") + '">Aim &amp; Cast on TV</button>' : '<button class="btn btn-lrg" disabled title="Targeting is not available on this screen">Not armable here</button>'))
      + '<div class="spell-hint">' + (passive ? 'Passive ability · info only (cannot be armed on TV)' : 'Arms the Targeting Banner on every view · press (A) on the pad to cast, (B) to cancel') + '</div></div>'
      + '</div>';
  } else {
    detail = '<div class="detail-head spell-head plaque p-wide"><span class="dname">Spellbook</span><span class="chip">—</span></div><div class="spell-body slate brass"><div class="jr-empty" style="margin:auto">No spells known by this member.</div></div>';
  }
  var head = '<div class="col-head"><span class="ct">Memorized &amp; Ready</span><span class="cs">' + esc(spellListLabel(S.spellList)) + ' · Level ' + S.spellLevel + '</span></div>';
  return '<div class="content"><div class="spells-top">'
    + '<div class="caster-toggle" title="Switch active caster">' + casterBtns + '</div>'
    + bookTabs
    + '<div class="level-pills">' + pills + '</div>'
    + '</div>'
    + '<div class="spells-grid">'
    + '<div class="spells-left">' + head + '<div class="ready-grid" data-keep="ready">' + slots + '</div></div>'
    + '<div class="spells-mid"><div class="col-head"><span class="ct">Known Spells</span><span class="cs">' + atLevel.length + ' spells · Level ' + S.spellLevel + '</span></div><div class="known-list" data-keep="known">' + knownRows + '</div></div>'
    + '<div class="spells-right">' + detail + '</div>'
    + '</div></div>';
}

)HTML" + R"HTML(// ---- TACTICS ----
function enemyStateWord(e) {
  var pct = e.max > 0 ? 100 * e.hp / e.max : 0;
  if (pct <= 10) return "Near Death";
  if (pct <= 30) return "Badly Wounded";
  if (pct <= 70) return "Injured";
  return "Healthy";
}
function enemySubText(e) {
  var m = member();
  var dx = (Number(e.x) || 0) - (Number(m.x) || 0);
  var dy = (Number(e.y) || 0) - (Number(m.y) || 0);
  var tiles = Math.round(Math.sqrt(dx * dx + dy * dy) / 32);
  return "Hostile · " + (tiles <= 1 ? "adjacent" : tiles + " tiles away");
}
function enemyCardHTML(e) {
  var pct = e.max > 0 ? Math.max(0, Math.min(100, Math.round(100 * e.hp / e.max))) : 0;
  var sel = S.tacticsSel === e.idx;
  return '<div class="enemy-card' + (sel ? " sel" : "") + '" data-key="enemy:' + e.id + '" data-act="tac-select" data-idx="' + e.idx + '">'
    + '<div class="enemy-crest">' + imgTag(A.pin_18, "") + '</div>'
    + '<div class="enemy-main"><div class="enemy-name">' + esc(e.name) + '</div><div class="enemy-sub">' + esc(enemySubText(e)) + '</div>'
    + '<div class="enemy-hpbar"><div class="enemy-hpfill" style="width:' + pct + '%"></div></div>'
    + '<div class="enemy-state num">' + enemyStateWord(e) + ' · ' + e.hp + ' / ' + e.max + ' HP</div></div>'
    + '<div class="enemy-side"><div class="enemy-dist num" style="line-height:1.15">' + pct + '%</div><div class="enemy-ac">HP</div></div></div>';
}
function doorCardHTML(d) {
  return '<button class="interact-card" data-key="door:' + d.id + '" data-act="cmd-toast" data-msg="' + esc(d.name + (d.locked ? " — Locked" : "") + (d.open ? " — Open" : " — Closed")) + '">'
    + '<div class="interact-slot">' + imgTag(A.icon_key, "") + '</div><div class="interact-name">' + esc(d.name) + '</div>'
    + '<span class="chip ' + (d.locked ? "red" : (d.open ? "green" : "gold")) + '">' + (d.locked ? "Locked" : (d.open ? "Open" : "Closed")) + '</span><div class="interact-sub">Door</div></button>';
}
function containerCardHTML(c) {
  var icon = c.kind === "pile" ? A.cont_ground : A.cont_chest;
  return '<button class="interact-card" data-key="container:' + c.id + '" data-act="cmd-toast" data-msg="' + esc(c.name + " — " + c.kind) + '">'
    + '<div class="interact-slot">' + imgTag(icon, "") + '</div><div class="interact-name">' + esc(c.name) + '</div>'
    + '<span class="chip gold">' + (c.kind === "pile" ? "Pile" : "Container") + '</span><div class="interact-sub">' + esc(c.kind) + '</div></button>';
}
function logLinesSig(log) { return JSON.stringify(log || []); }
function logLinesHTML(log) {
  return (log || []).slice(-16).map(function (line) {
    var cls = "sys";
    if (/critical/i.test(line)) cls = "crit";
    else if (/heal|cures|restore/i.test(line)) cls = "heal";
    else if (/damage/i.test(line)) cls = "dmg";
    else if (/save/i.test(line)) cls = "save";
    else if (/casts|spell/i.test(line)) cls = "magic";
    return '<div class="ll"><span class="turn num">›</span><span><span class="' + cls + '">' + esc(line) + '</span></span></div>';
  }).join("") || '<div class="ll"><span class="turn num">›</span><span class="sys">No combat log lines yet.</span></div>';
}
function tacticsHTML() {
  var m = member();
  var s = SNAPSHOT || {};
  var enemies = D.enemies.map(enemyCardHTML).join("") || '<div class="jr-empty">No hostiles visible on explored tiles.</div>';
  var inter = D.doors.map(doorCardHTML).join("") + D.containers.map(containerCardHTML).join("");
  if (!inter) inter = '<div class="jr-empty">No doors or containers visible on explored tiles.</div>';
  var quickSpells = spellsOf(m).filter(function (sp) { return (sp.castable || 0) > 0 && sp.targeted !== false; }).slice(0, 3);
  var quickItems = (m.inventory || []).filter(isUsableItem).slice(0, 3);
  var weapons = equippedItems(m).filter(function (it) { return it.slot >= 43 || it.slot === 9; }).slice(0, 3);
  var deck = "";
  var deckKeys = ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Q", "E", "R", "T"];
  var deckKeyIdx = 0;
  function nextKey() { return deckKeys[deckKeyIdx++] || ""; }
  function tile(inner, act, extra, activeKey) {
    var tlNow = targetingLive();
    var on = S.actionActive === activeKey || (!!activeKey && armMatches(tlNow, activeKey, m.idx));
    return '<button class="action-tile' + (on ? " active" : "") + '" data-act="' + act + '" ' + (extra || "") + '>' + inner + '</button>';
  }
  function slot(inner, label, cnt, key) {
    return '<div class="action-slot">' + inner + (cnt ? '<span class="slot-cnt num">' + esc(cnt) + '</span>' : '') + '</div><span class="tlbl">' + esc(label) + '</span>' + (key ? '<span class="key">' + esc(key) + '</span>' : '');
  }
  deck += tile(slot(imgTag(A.combat_attack, "act"), "Attack", "", nextKey()), "action", 'data-id="attack" data-msg="Attack ready — choose target on TV with the pad"', "attack");
  deck += tile(slot(imgTag(A.combat_guard, "act"), "Guard", "", nextKey()), "action", 'data-id="guard" data-msg="Defensive stance — TV-side action"', "guard");
  for (var w = 0; w < 3; w++) {
    if (!weapons[w]) continue;
    deck += tile(slot(imgTag(itemIconUrl(weapons[w]), "act"), weapons[w].name || weapons[w].resref, "", nextKey()), "action", 'data-id="weapon' + w + '" data-msg="' + esc((weapons[w].name || weapons[w].resref) + " — quick weapon") + '"', "weapon" + w);
  }
  for (var i = 0; i < 3; i++) {
    if (!quickSpells[i]) continue;
    var sp = quickSpells[i];
    deck += tile(slot(imgTag(bamUrl(sp.icon || sp.resref, 0), "act"), sp.name || sp.resref, (sp.castable || 0) + "/" + (sp.memorized || 0), nextKey()), "arm-spell", 'data-list="' + sp.list + '" data-level="' + sp.level + '" data-resref="' + esc(sp.resref) + '" data-name="' + esc(sp.name || sp.resref) + '" data-icon="' + esc(sp.icon || "") + '"', sp.resref);
  }
  deck += tile(slot(imgTag(A.combat_crown, "act"), "Class Ability", "", nextKey()), "action", 'data-id="class" data-msg="' + esc(m.cls) + ' class ability — TV-side action"', "class");
  for (var j = 0; j < 3; j++) {
    if (!quickItems[j]) continue;
    var it = quickItems[j];
    deck += tile(slot(imgTag(itemIconUrl(it), "act"), (it.name || it.resref).replace(/^(Potion|Oil|Scroll) of /, ""), "×1", nextKey()), "arm-item", 'data-slot="' + it.slot + '" data-resref="' + esc(it.resref) + '" data-name="' + esc(it.name || it.resref) + '" data-icon="' + esc(it.icon || "") + '"', it.resref);
  }
  deck += tile(slot(imgTag(A.combat_turn, "act"), "Turn / Talk", "", nextKey()), "action", 'data-id="turn" data-msg="Turn / Talk — TV-side action"', "turn");
  deck += tile(slot(imgTag(A.combat_search, "act"), "Search", "", nextKey()), 'action', 'data-id="search" data-msg="Search — TV-side action"', "search");

  var log = s.combat_log || [];
  var logLines = logLinesHTML(log);
  return '<div class="content"><div class="tactics-grid">'
    + '<div class="tac-left">'
    + '<div class="tac-head plaque p-jrnl"><span class="tt">Nearby Enemies</span><span class="ts" id="tacEnemyCount">' + plural(D.enemies.length, "hostile") + ' · explored tiles</span></div>'
    + '<div class="enemy-list" id="tacEnemies" style="overflow-y:auto;max-height:430px">' + enemies + '</div>'
    + '<div class="tac-subhead"><span class="tt">Doors &amp; Interactables</span><span class="cs tiny" id="tacInteractCount">' + plural(D.doors.length, "door") + ' · ' + plural(D.containers.length, "container") + '</span></div>'
    + '<div class="interact-row" id="tacInteract" style="height:auto;min-height:252px;max-height:262px;overflow-y:auto">' + inter + '</div>'
    + '</div>'
    + '<div class="tac-right">'
    + '<div class="deck-head plaque p-jrnl"><span class="dh-t">' + esc(m.full) + ' — Actions</span><span class="dh-s" id="tacDeckState">' + esc(m.cls) + ' ' + m.lvl + (s.paused ? ' · PAUSED' : ' · LIVE') + '</span></div>'
    + '<div class="action-deck" id="tacDeck">' + deck + '</div>'
    + '<div class="log-wrap"><div class="log-well slate brass">'
    + '<div class="log-head"><span>Combat Log</span><span id="tacLogCount">' + plural(log.length, "entry", "entries") + '</span></div>'
    + '<div class="log-lines" data-keep="log" id="logLines">' + logLines + '</div></div>'
    + '<button class="sage-panel' + (s.paused ? " paused" : "") + ' disabled" id="tacSage" disabled title="Pause on the TV with the pad (START)"><span class="sage-socket">' + imgTag(A.pause_sage_orb, "") + '</span><span class="sage-txt"><span class="st-main" id="tacSageMain">' + (s.paused ? "Resume Time" : "Pause Time") + '</span><span class="st-sub"><span class="dot"></span><span id="tacSageSub">' + (s.paused ? "PAUSED · TV PAD START" : "LIVE · TV PAD START") + '</span></span></span></button>'
    + '</div>'
    + '</div>'
    + '</div></div>';
}
)HTML" + R"HTML(function syncTacticsLive() {
  var s = SNAPSHOT || {};
  var m = member();
  var enemies = document.getElementById("tacEnemies");
  if (enemies) {
    var emap = {};
    enemies.querySelectorAll(".enemy-card[data-key]").forEach(function (el) { emap[el.getAttribute("data-key")] = el; });
    var keep = {};
    for (var i = 0; i < D.enemies.length; i++) {
      var e = D.enemies[i];
      var k = "enemy:" + e.id;
      keep[k] = true;
      var card = emap[k];
      if (!card) {
        card = htmlToEl(enemyCardHTML(e));
        if (card) enemies.appendChild(card);
      }
      if (!card) continue;
      card.setAttribute("data-idx", String(e.idx));
      card.classList.toggle("sel", S.tacticsSel === e.idx);
      var nm = card.querySelector(".enemy-name");
      if (nm && nm.textContent !== e.name) nm.textContent = e.name;
      var sub = card.querySelector(".enemy-sub");
      var subTxt = enemySubText(e);
      if (sub && sub.textContent !== subTxt) sub.textContent = subTxt;
      var pct = e.max > 0 ? Math.max(0, Math.min(100, Math.round(100 * e.hp / e.max))) : 0;
      var fill = card.querySelector(".enemy-hpfill");
      if (fill) fill.style.width = pct + "%";
      var word = enemyStateWord(e);
      var state = card.querySelector(".enemy-state");
      var stateTxt = word + " · " + e.hp + " / " + e.max + " HP";
      if (state && state.textContent !== stateTxt) state.textContent = stateTxt;
      var dist = card.querySelector(".enemy-dist");
      var pctTxt = pct + "%";
      if (dist && dist.textContent !== pctTxt) dist.textContent = pctTxt;
    }
    for (var k2 in emap) { if (!keep[k2]) emap[k2].remove(); }
    var hasReal = enemies.querySelector(".enemy-card") != null;
    var empty = enemies.querySelector(".jr-empty");
    if (!hasReal && !empty) enemies.appendChild(htmlToEl('<div class="jr-empty">No hostiles visible on explored tiles.</div>'));
    if (hasReal && empty) empty.remove();
  }
  var interHost = document.getElementById("tacInteract");
  if (interHost) {
    var imap = {};
    interHost.querySelectorAll(".interact-card[data-key]").forEach(function (el) { imap[el.getAttribute("data-key")] = el; });
    var ikeep = {};
    function syncInter(key, html, update) {
      ikeep[key] = true;
      var card = imap[key];
      if (!card) {
        card = htmlToEl(html);
        if (card) interHost.appendChild(card);
      }
      if (card && update) update(card);
    }
    D.doors.forEach(function (d) {
      syncInter("door:" + d.id, doorCardHTML(d), function (card) {
        card.setAttribute("data-msg", d.name + (d.locked ? " — Locked" : "") + (d.open ? " — Open" : " — Closed"));
        var nm = card.querySelector(".interact-name");
        if (nm && nm.textContent !== d.name) nm.textContent = d.name;
        var chip = card.querySelector(".chip");
        if (chip) {
          var cls = "chip " + (d.locked ? "red" : (d.open ? "green" : "gold"));
          var txt = d.locked ? "Locked" : (d.open ? "Open" : "Closed");
          if (chip.className !== cls) chip.className = cls;
          if (chip.textContent !== txt) chip.textContent = txt;
        }
      });
    });
    D.containers.forEach(function (c) {
      syncInter("container:" + c.id, containerCardHTML(c), function (card) {
        card.setAttribute("data-msg", c.name + " — " + c.kind);
        var nm = card.querySelector(".interact-name");
        if (nm && nm.textContent !== c.name) nm.textContent = c.name;
      });
    });
    for (var ik in imap) { if (!ikeep[ik]) imap[ik].remove(); }
    var hasI = interHost.querySelector(".interact-card") != null;
    var emptyI = interHost.querySelector(".jr-empty");
    if (!hasI && !emptyI) interHost.appendChild(htmlToEl('<div class="jr-empty">No doors or containers visible on explored tiles.</div>'));
    if (hasI && emptyI) emptyI.remove();
  }
  setText("tacEnemyCount", plural(D.enemies.length, "hostile") + " · explored tiles");
  setText("tacInteractCount", plural(D.doors.length, "door") + " · " + plural(D.containers.length, "container"));
  var tl = targetingLive();
  var deck = document.getElementById("tacDeck");
  if (deck) {
    deck.querySelectorAll(".action-tile").forEach(function (el) {
      var key = el.getAttribute("data-id") || el.getAttribute("data-resref");
      el.classList.toggle("active", !!(S.actionActive === key || (key && armMatches(tl, key, m.idx))));
    });
  }
  setText("tacDeckState", m.cls + " " + m.lvl + (s.paused ? " · PAUSED" : " · LIVE"));
  var sage = document.getElementById("tacSage");
  if (sage) sage.classList.toggle("paused", !!s.paused);
  setText("tacSageMain", s.paused ? "Resume Time" : "Pause Time");
  setText("tacSageSub", s.paused ? "PAUSED · TV PAD START" : "LIVE · TV PAD START");
  var log = s.combat_log || [];
  setText("tacLogCount", plural(log.length, "entry", "entries"));
  var logEl = document.getElementById("logLines");
  var sig = logLinesSig(log);
  if (logEl && last.tacLog !== sig) {
    last.tacLog = sig;
    logEl.innerHTML = logLinesHTML(log);
    logEl.scrollTop = logEl.scrollHeight;
  }
}
function tacticsDeckMemberSig(m) {
  return [m.idx, m.id, m.full, m.cls, m.lvl,
    spellsOf(m).filter(function (sp) { return (sp.castable || 0) > 0 && sp.targeted !== false; }).slice(0, 3).map(function (sp) { return [sp.list, sp.level, sp.resref, sp.name, sp.icon, sp.castable, sp.memorized].join("/"); }).join(","),
    equippedItems(m).filter(function (it) { return it.slot >= 43 || it.slot === 9; }).slice(0, 3).map(function (it) { return [it.slot, it.resref, it.name, it.icon].join("/"); }).join(","),
    (m.inventory || []).filter(isUsableItem).slice(0, 3).map(function (it) { return [it.slot, it.resref, it.name, it.icon].join("/"); }).join(",")].join("|");
}
function tacticsFp() { return tacticsDeckMemberSig(member()); }

// ---- JOURNAL ----
function journalKey(e, i) { return (e.chapter || 0) + ":" + (e.strref || 0) + ":" + i; }
function journalTitle(e) {
  var text = String(e.text || "").replace(/\s+/g, " ").trim();
  if (!text) return "(empty entry)";
  return text.length > 62 ? text.slice(0, 62) + "…" : text;
}
function journalFullTitle(e) {
  var raw = String(e.text || "");
  var first = raw.split(/\n\s*\n|\n/)[0] || raw;
  var text = first.replace(/\s+/g, " ").trim();
  return text || "(empty entry)";
}
function journalChapterLabel(ch) {
  return ch === 0 || ch === undefined ? "Prologue" : (ch === 1 ? "Chapter 1" : "Chapter " + ch);
}
function journalTypeLabel(e) {
  if (e && e.type_label) return String(e.type_label);
  switch (Number(e && e.type)) {
    case 1: return "Quest";
    case 2: return "Quest Complete";
    case 4: return "User";
    default: return "Entry";
  }
}
function journalTimeLabel(e) {
  if (e && e.time_label) return String(e.time_label);
  var t = Math.max(0, Number(e && e.time) || 0);
  var day = Math.floor(t / 108000) + 1;
  var hour = Math.floor((t % 108000) / 4500);
  return "Day " + day + ", " + (hour < 10 ? "0" + hour : hour) + ":00";
}
function journalMetaHTML(e) {
  return esc(journalChapterLabel(e.chapter || 0)) + ' · ' + esc(journalTypeLabel(e)) + ' · recorded by ' + (e.character === 255 ? "You" : "Party") + ' · ' + esc(journalTimeLabel(e));
}
function journalHTML() {
  var s = SNAPSHOT || {};
  var entries = (s.journal || []).map(function (e, i) {
    return Object.assign({ key: journalKey(e, i), order: i }, e);
  });
  var chapters = [];
  entries.forEach(function (e) { if (chapters.indexOf(e.chapter || 0) < 0) chapters.push(e.chapter || 0); });
  chapters.sort(function (a, b) { return a - b; });
  var filters = ["All"].concat(chapters.map(journalChapterLabel));
  var tabs = filters.map(function (f) {
    return '<button class="jtab' + (S.journalFilter === f ? " active" : "") + '" data-act="journal-filter" data-f="' + esc(f) + '">' + esc(f) + '</button>';
  }).join("");
  var q = (S.journalSearch || "").trim().toLowerCase();
  var list = entries.filter(function (e) {
    var chLabel = journalChapterLabel(e.chapter || 0);
    var okFilter = S.journalFilter === "All" || chLabel === S.journalFilter;
    return okFilter && (!q || String(e.text || "").toLowerCase().indexOf(q) >= 0);
  });
  var selKey = S.journalSel;
  var entry = list.filter(function (e) { return e.key === selKey; })[0];
  if (!entry && list.length) { entry = list[0]; S.journalSel = entry.key; }
  var rows = list.map(function (e) {
    return '<button class="jrow' + (entry && entry.key === e.key ? " sel" : "") + '" data-act="journal-sel" data-key="' + esc(e.key) + '">'
      + '<div class="jrow-top"><div class="jrt">' + esc(journalTitle(e)) + '</div><span class="chip gold jr-s">' + esc(journalChapterLabel(e.chapter || 0)) + '</span></div>'
      + '<div class="jrm">' + journalMetaHTML(e) + '</div></button>';
  }).join("") || '<div class="jr-empty">No journal entries match your filter.</div>';
  var reader = "";
  if (entry) {
    var paras = String(entry.text || "").split(/\n+/).filter(function (p) { return p.trim().length; });
    if (!paras.length) paras = ["(empty entry)"];
    var body = paras.map(function (p, pi) {
      return pi === 0 ? '<p><span class="dropcap">' + esc(p.charAt(0)) + '</span>' + esc(p.slice(1)) + '</p>' : '<p>' + esc(p) + '</p>';
    }).join("");
    reader = '<div class="jr-kicker"><span class="chip gold">' + esc(journalChapterLabel(entry.chapter || 0)) + '</span></div>'
      + '<h2 class="jr-title">' + esc(journalFullTitle(entry)) + '</h2>'
      + '<div class="jr-meta">' + journalMetaHTML(entry) + '</div>'
      + '<div class="jr-rule"></div><div class="jr-body">' + body + '</div>'
      + '<div class="jr-pad"></div>';
  } else {
    reader = '<div class="jr-empty" style="margin:auto">Select an entry on the left.</div>';
  }
  return '<div class="content"><div class="journal-frame">'
    + '<div class="jf-strip top"></div><div class="jf-strip bottom"></div><div class="jf-strip left"></div><div class="jf-strip right"></div>'
    + '<div class="jf-corner tl"></div><div class="jf-corner tr"></div><div class="jf-corner bl"></div><div class="jf-corner br"></div>'
    + '<div class="jf-trim"></div>'
    + '<div class="jf-rivet tl"></div><div class="jf-rivet tr"></div><div class="jf-rivet bl"></div><div class="jf-rivet br"></div>'
    + '<div class="journal-inner">'
    + '<div class="jhead">'
    + '<div class="jtitle plaque p-jrnl"><div class="jt1">Journal</div><div class="jt2">' + plural(entries.length, "entry", "entries") + ' · ' + esc(areaName()) + '</div></div>'
    + '<div class="jtabs">' + tabs + '</div>'
    + '<div class="jsearch-wrap"><input class="jsearch" id="jsearchLive" type="text" placeholder="Search journal…" value="' + esc(S.journalSearch || "") + '"></div>'
    + '</div>'
    + '<div class="jbody">'
    + '<div class="jlist" data-keep="jlist">' + rows + '</div>'
    + '<div class="jreader slate brass" data-keep="jreader">' + reader + '</div>'
    + '</div>'
    + '</div></div></div>';
}

// ---- MENU ----
function parsePadStatus(raw) {
  var value = raw;
  for (var i = 0; i < 4 && typeof value === "string"; i++) {
    var text = value.trim();
    if (!text) return null;
    try { value = JSON.parse(text); } catch (e) { return null; }
  }
  return value && typeof value === "object" && !Array.isArray(value) ? value : null;
}
function padStatusInfo() {
  var shell = !!(window.Iwd2Shell);
  if (!shell) return { connected: false, dot: "g", text: "DESKTOP BROWSER · 2ND WINDOW" };
  var raw = null;
  try {
    if (typeof window.Iwd2Shell.getPadStatus === "function") raw = window.Iwd2Shell.getPadStatus();
  } catch (e) { raw = null; }
  var p = parsePadStatus(raw);
  S.padStatus = p;
  if (!p) {
    if (raw === null || raw === undefined || raw === "") return { connected: false, dot: "a", text: "Shell ready · no pad status yet" };
    var plain = String(raw).replace(/^"+|"+$/g, "").replace(/\s+/g, " ").trim();
    return { connected: false, dot: "a", text: plain ? plain.slice(0, 40) : "Pad status unavailable" };
  }
  var connected = p.connected !== undefined ? !!p.connected
    : (p.state !== undefined ? String(p.state).toUpperCase() === "CONNECTED" : true);
  var hzRaw = p.hz !== undefined ? p.hz : (p.rate !== undefined ? p.rate : (p.udp_hz !== undefined ? p.udp_hz : (p.packets_hz !== undefined ? p.packets_hz : p.packet_rate)));
  var hz = hzRaw === undefined || hzRaw === null || hzRaw === "" ? NaN : Number(hzRaw);
  if (!isFinite(hz) || hz <= 0) hz = NaN;
  var pktsRaw = p.packetsSent !== undefined ? p.packetsSent
    : (p.packets !== undefined ? p.packets
    : (p.pkts !== undefined ? p.pkts
    : (p.tx !== undefined ? p.tx
    : (p.tx_packets !== undefined ? p.tx_packets
    : (p.txPackets !== undefined ? p.txPackets
    : (p.tx_pkts !== undefined ? p.tx_pkts
    : (p.packet_count !== undefined ? p.packet_count
    : (p.packetCount !== undefined ? p.packetCount
    : (p.frames !== undefined ? p.frames : 0)))))))));
  var pkts = Number(pktsRaw);
  if (!isFinite(pkts) || pkts < 0) pkts = 0;
  var hzText = isFinite(hz) ? (Math.round(hz * 10) / 10) + " Hz" : "— Hz";
  var text = (connected ? "CONNECTED" : "DISCONNECTED") + " · " + hzText + " · " + Math.round(pkts) + " pkts";
  return { connected: connected, dot: connected ? "g" : "r", text: text, hz: isFinite(hz) ? hz : null, pkts: pkts };
}
function menuHTML() {
  var s = SNAPSHOT || {};
  var c = caps();
  var shell = !!(window.Iwd2Shell);
  var pad = padStatusInfo();
  var target = targetingLive();
  var pairToken = TOKEN ? TOKEN.slice(0, 4) + "…" + TOKEN.slice(-4) : "(missing ?t=)";
  var host = location.host || "127.0.0.1";
  var hd = c.assets_hd ? "4× HD pack loaded" : "1× game art (no HD pack)";
  var screenLabel = s.screen || (s.world_active ? "world" : "menu");
  var screenValue = screenLabel + (s.area ? " · " + s.area : "");
  var layoutLabel = narrowLayout() ? "Portrait / second-monitor layout" : "Odin 3 Portal · 1920×1080";
  var headSub = narrowLayout() ? esc(layoutLabel) + " · live" : esc(layoutLabel) + " · Companion live";
  return '<div class="content"><div class="menu-wrap"><div class="menu-tablet"><div class="menu-in">'
    + '<div class="menu-head plaque p-jrnl"><span class="mh1">Connection &amp; Handheld Settings</span><span class="mh2">' + headSub + '</span></div>'
    + '<div class="menu-cols">'
    + '<div class="menu-col">'
    + '<div class="mcard"><h4>Game Host</h4>'
    + '<div class="field-row"><span class="field-lbl">Host</span><div class="field-val">' + esc(host) + '</div></div>'
    + '<div class="field-row"><span class="field-lbl">Pairing Token</span><div class="field-val right"><span>' + esc(pairToken) + '</span><span class="chip gold">' + (S.lastError ? "Reconnecting" : "Paired") + '</span></div></div>'
)HTML" + R"HTML(    + '<div class="field-row"><span class="field-lbl">Screen</span><div class="field-val">' + esc(screenValue) + '</div></div>'
    + '</div>'
    + '<div class="mcard"><h4>Live Telemetry</h4><div class="tel-row">'
    + '<div class="tel-badge"><div class="tb-k">Snapshot HTTP</div><div class="tb-v num"><span class="dot ' + (S.lastError ? "r" : "g") + '" id="menuHttpDot"></span><span class="tb-t" id="menuHttpText">/api/snapshot · 4 Hz' + (S.lastError ? " · " + esc(S.lastError) : " · live") + '</span></div></div>'
    + '<div class="tel-badge"><div class="tb-k">' + (shell ? "Pad UDP" : "Shell Bridge") + '</div><div class="tb-v num"><span class="dot ' + pad.dot + '" id="menuPadDot"></span><span class="tb-t" id="menuPadText">' + esc(pad.text) + '</span></div></div>'
    + '<div class="tel-badge"><div class="tb-k">Targeting Handoff</div><div class="tb-v num"><span class="dot ' + (target ? "a" : "g") + '" id="menuTargetDot"></span><span class="tb-t" id="menuTargetText">' + (target ? "Armed · " + esc(target.name) : "Idle · ready") + '</span></div></div>'
    + '</div></div>'
    + '<div class="mcard"><h4>Capabilities</h4>'
    + '<div class="cap-row"><span class="ck">targeting (arm / cancel on TV)</span><span class="chip ' + (c.targeting ? "green" : "") + '">' + (c.targeting ? "enabled" : "off") + '</span></div>'
    + '<div class="cap-row"><span class="ck">pad_udp (60 Hz gamepad transport)</span><span class="chip ' + (c.pad_udp ? "green" : "") + '">' + (c.pad_udp ? "enabled" : "off") + '</span></div>'
    + '<div class="cap-row"><span class="ck">inventory / dialogue changes</span><span class="chip">TV only</span></div>'
    + '<div class="cap-row"><span class="ck">assets_mos (MOS panels &amp; crops)</span><span class="chip gold">' + (c.assets_mos ? "true" : "false") + '</span></div>'
    + '<div class="cap-row"><span class="ck">assets_map (area map + fog of war)</span><span class="chip gold">' + (c.assets_map ? "true" : "false") + '</span></div>'
    + '<div class="cap-row" style="border-bottom:0"><span class="ck">assets_hd (HD .HDM / .HDB pack)</span><span class="chip ' + (c.assets_hd ? "green" : "") + '">' + (c.assets_hd ? "true · 4×" : "false · 1×") + '</span></div>'
    + '</div>'
    + '</div>'
    + '<div class="menu-col">'
    + '<div class="mcard"><h4>Handheld Display &amp; Shell</h4>'
    + '<div class="mnote"><b>Device:</b> AYN Odin 3 Portal · 7″ <span class="k">1920×1080 landscape</span><br>'
    + '<b>Shell bridge:</b> ' + (shell ? "window.Iwd2Shell detected · haptics + UDP pad status live" : "DESKTOP BROWSER · 2ND WINDOW") + '<br>'
    + '<b>Layout:</b> persistent party strip · master-detail with zero hover tooltips · bottom icon dock · targeting banner across all views.</div>'
    + '</div>'
    + '<div class="mcard"><h4>Asset Boundary</h4>'
    + '<div class="mnote">This companion ships <b>zero game art</b>. Every panel, portrait, icon and map is decoded at runtime from the player’s own IWD2 install (<span class="k">' + esc(hd) + '</span>) and cached server-side.</div>'
    + '</div>'
    + '<div class="mcard"><h4>Pad Mapping (UDP 60 Hz)</h4><div class="pad-grid">'
    + '<div class="pad-row"><span class="pk">A</span><span class="pd">Cast armed spell / target</span></div>'
    + '<div class="pad-row"><span class="pk">B</span><span class="pd">Cancel targeting banner</span></div>'
    + '<div class="pad-row"><span class="pk">START</span><span class="pd">Pause · sage clock orb</span></div>'
    + '<div class="pad-row"><span class="pk">L-STICK</span><span class="pd">Pan map · cursor on TV</span></div>'
    + '<div class="pad-row"><span class="pk">LB / RB</span><span class="pd">Cycle party members</span></div>'
    + '<div class="pad-row"><span class="pk">Y</span><span class="pd">Inventory / Gear</span></div>'
    + '<div class="pad-row"><span class="pk">X</span><span class="pd">Character record on TV</span></div>'
    + '<div class="pad-row"><span class="pk">L1 + R1</span><span class="pd">Toggle Clean HUD</span></div>'
    + '<div class="pad-row"><span class="pk">L3 / R3</span><span class="pd">Toggle radial wheels</span></div>'
    + '<div class="pad-row"><span class="pk">M1 / M2</span><span class="pd">Hold radial wheels</span></div>'
    + '</div></div>'
    + '<div class="menu-actions"><button class="btn btn-lrg" disabled title="Settings are managed on the TV">Save Settings</button>'
    + '<button class="btn btn-med" data-act="cmd-toast" data-msg="Connection healthy — HTTP 4 Hz' + (shell ? ' · UDP 60 Hz pad' : '') + '">Test Connection</button>'
    + '<span class="chip ' + (S.lastError ? "red" : "green") + '" style="margin-left:auto"><span class="dot ' + (S.lastError ? "r" : "g") + '"></span> ' + (S.lastError ? "Reconnecting" : "Connected") + '</span></div>'
    + '</div>'
    + '</div>'
    + '</div></div></div></div>';
}

// ---- ASSEMBLY ----
var last = { screenClass: null, stripBase: null, stripActive: null, main: null, mainView: null, mainFp: null, tacLog: null, banner: null, conn: null, toast: null };

function mountShell(host) {
  host.innerHTML = '<div class="screen" id="screen">'
    + '<div id="stripHost"></div>'
    + '<div class="target-banner" id="tbanner" aria-hidden="true">'
    + '<img class="tb-ic" id="tbIcon" alt="">'
    + '<div class="tb-text"><div class="tb-kicker" id="tbKicker"></div><div class="tb-name" id="tbName"></div><div class="tb-sub" id="tbSub"></div></div>'
    + '<div class="tb-aim">Aim on TV — <span class="pad">A</span> Cast · <span class="pad">B</span> Cancel</div>'
    + '<button class="btn btn-med" data-act="cancel-arm">Cancel</button></div>'
    + '<div id="mainHost"></div>'
    + dockHTML()
    + '<div id="connHost"></div>'
    + '<div id="toastHost"></div>'
    + '</div>';
  last.screenClass = null;
  last.stripBase = null;
  last.stripActive = null;
  last.main = null;
  last.mainView = null;
  last.mainFp = null;
  last.tacLog = null;
  last.banner = null;
  last.conn = null;
  last.toast = null;
}
)HTML" + R"HTML(function stripStructureKey() {
  return D.party.map(function (m) { return [m.idx, m.id, m.present ? 1 : 0, m.portrait].join("/"); }).join("~");
}
function syncStrip() {
  var host = document.getElementById("stripHost");
  if (!host) return;
  var strip = host.querySelector(".strip");
  if (!strip) return;
  var sub = document.getElementById("stripSub");
  if (sub) { var subTxt = stripSubText(); if (sub.textContent !== subTxt) sub.textContent = subTxt; }
  var dchip = document.getElementById("stripDialogChip");
  if (dchip) dchip.classList.toggle("on", !!(SNAPSHOT && SNAPSHOT.dialog_active));
  D.party.forEach(function (m, i) {
    var card = strip.querySelector('.member[data-idx="' + i + '"]');
    if (!card) return;
    card.classList.toggle("active", i === S.active);
    card.setAttribute("title", "Inspect " + m.full);
    var nm = card.querySelector('[data-f="name"]');
    if (nm && nm.textContent !== m.name) nm.textContent = m.name;
    var cs = card.querySelector('[data-f="cls"]');
    if (cs && cs.textContent !== m.cls) cs.textContent = m.cls;
    var lv = card.querySelector('[data-f="lvl"]');
    var lvTxt = "LV " + m.lvl;
    if (lv && lv.textContent !== lvTxt) lv.textContent = lvTxt;
    var hp = card.querySelector('[data-f="hp"]');
    if (hp && hp.textContent !== String(m.hp)) hp.textContent = String(m.hp);
    var mx = card.querySelector('[data-f="maxhp"]');
    if (mx && mx.textContent !== String(m.max)) mx.textContent = String(m.max);
    var fill = card.querySelector('[data-f="hpfill"]');
    if (fill) {
      var pct = m.max > 0 ? Math.max(0, Math.min(100, Math.round(100 * m.hp / m.max))) : 0;
      fill.style.width = pct + "%";
      var fc = "m-hpfill " + hpClass(m);
      if (fill.className !== fc) fill.className = fc;
    }
    var st = card.querySelector('[data-f="status"]');
    var sig = effectSig(m);
    if (st && st.getAttribute("data-sig") !== sig) {
      st.setAttribute("data-sig", sig);
      st.innerHTML = statusIconsHTML(m);
    }
  });
}
function updateStrip(nostrip) {
  var stripHost = document.getElementById("stripHost");
  if (!stripHost) return;
  stripHost.style.display = nostrip ? "none" : "";
  if (nostrip) return;
  var sk = stripStructureKey();
  if (last.stripBase !== sk || !stripHost.querySelector(".strip")) {
    stripHost.innerHTML = stripHTML(S.active);
    last.stripBase = sk;
    last.stripActive = S.active;
  }
  syncStrip();
}

function updateDock(view) {
  var dock = document.getElementById("dock");
  if (!dock) return;
  dock.querySelectorAll(".dock-btn").forEach(function (btn) {
    btn.classList.toggle("active", btn.getAttribute("data-view") === view);
  });
}

function viewInnerHTML(view) {
  if (view === "map") return mapHTML();
  if (view === "party") return partyHTML();
  if (view === "gear") return gearHTML();
  if (view === "spells") return spellsHTML();
  if (view === "tactics") return tacticsHTML();
  if (view === "journal") return journalHTML();
  return menuHTML();
}
)HTML" + R"HTML(function stableMember(m) {
  return {
    idx: m.idx, id: m.id, present: m.present, name: m.name, full: m.full, cls: m.cls, race: m.race,
    lvl: m.lvl, hp: m.hp, max: m.max, xp: m.xp, gold: m.gold, ac: m.ac, bab: m.bab,
    saves: m.saves, abilities: m.abilities, encumbrance: m.encumbrance, portrait: m.portrait,
    effects: m.effects, inventory: m.inventory, spells: m.spells, skills: m.skills, skillsNamed: m.skillsNamed
  };
}
function targetingKey() {
  var t = targetingLive();
  if (!t) return "";
  return [t.kind || "", t.name || "", t.sub || "", t.resref || "", t.iconName || "", t.member === undefined ? "" : t.member].join("|");
}
function partyFp() {
  var s = SNAPSHOT || {};
  return [S.active, S.partyTab, JSON.stringify(stableMember(member())), s.gold || 0].join("~");
}
function gearFp() {
  var s = SNAPSHOT || {};
  return [S.active, S.gearSel, S.gearFilter, JSON.stringify(stableMember(member())), s.gold || 0, canTarget() ? 1 : 0].join("~");
}
function spellsFp() {
  var m = member();
  var casters = D.party.filter(function (p) { return spellsOf(p).length > 0; }).map(function (p) { return [p.idx, p.id, p.name, p.cls, p.lvl].join("/"); }).join(",");
  return [S.active, S.spellList, S.spellLevel, S.spellSel, JSON.stringify(stableMember(m)), casters, canTarget() ? 1 : 0, targetingKey()].join("~");
}
function journalFp() {
  return [JSON.stringify((SNAPSHOT && SNAPSHOT.journal) || []), areaName(), S.journalFilter, S.journalSel, S.journalSearch].join("~");
}
function menuFp() {
  var s = SNAPSHOT || {};
  return [s.screen || "", s.area || "", s.world_active ? 1 : 0, s.screen ? "" : (s.world_active ? "world" : "menu"),
    S.lastError || "", JSON.stringify(caps()), targetingKey(), window.Iwd2Shell ? 1 : 0, narrowLayout() ? "narrow" : "wide"].join("~");
}
function viewFingerprint(view) {
  if (view === "map") return mapFp();
  if (view === "tactics") return tacticsFp();
  if (view === "party") return partyFp();
  if (view === "gear") return gearFp();
  if (view === "spells") return spellsFp();
  if (view === "journal") return journalFp();
  return menuFp();
}
function syncPartyLive() {
  var m = member();
  if (!m) return;
}
function syncMenuLive() {
  var target = targetingLive();
  var err = S.lastError;
  var httpDot = document.getElementById("menuHttpDot");
  if (httpDot) httpDot.className = "dot " + (err ? "r" : "g");
  setText("menuHttpText", "/api/snapshot · 4 Hz" + (err ? " · " + err : " · live"));
  var pad = padStatusInfo();
  var padDot = document.getElementById("menuPadDot");
  if (padDot) padDot.className = "dot " + pad.dot;
  setText("menuPadText", pad.text);
  var tDot = document.getElementById("menuTargetDot");
  if (tDot) tDot.className = "dot " + (target ? "a" : "g");
  setText("menuTargetText", target ? "Armed · " + target.name : "Idle · ready");
}
function liveSync(view) {
  if (view === "map") syncMapView();
  else if (view === "party") syncPartyLive();
  else if (view === "tactics") syncTacticsLive();
  else if (view === "menu") syncMenuLive();
}

function mountMainHTML(mainHost, html) {
  var scrolls = {};
  mainHost.querySelectorAll("[data-keep]").forEach(function (el) { scrolls[el.getAttribute("data-keep")] = el.scrollTop; });
  var focusId = document.activeElement && document.activeElement.id;
  var focusSel = null;
  try { focusSel = document.activeElement && document.activeElement.selectionStart; } catch (e) {}
  mainHost.innerHTML = html;
  mainHost.querySelectorAll("[data-keep]").forEach(function (el) {
    var key = el.getAttribute("data-keep");
    if (key === "log") el.scrollTop = el.scrollHeight;
    else if (scrolls[key] !== undefined) el.scrollTop = scrolls[key];
  });
  if (focusId) {
    var el = document.getElementById(focusId);
    if (el) { el.focus(); try { if (focusSel !== null && el.setSelectionRange) el.setSelectionRange(focusSel, focusSel); } catch (e) {} }
  }
}
function updateMain(view) {
  var mainHost = document.getElementById("mainHost");
  if (!mainHost) return;
  var fp = viewFingerprint(view);
  if (last.mainView === view && last.mainFp === fp && mainHost.firstElementChild) {
    liveSync(view);
    return;
  }
  var html = viewInnerHTML(view);
  last.mainView = view;
  last.mainFp = viewFingerprint(view);
  last.main = html;
  last.tacLog = null;
  mountMainHTML(mainHost, html);
  liveSync(view);
}

function updateConn() {
  var connHost = document.getElementById("connHost");
  if (!connHost) return;
  var conn = S.lastError && S.lastGood ? "Reconnecting… stale " + Math.round((Date.now() - S.lastGood) / 1000) + "s · " + S.lastError : (S.lastError ? "Not connected · " + S.lastError : "");
  if (conn === last.conn) return;
  last.conn = conn;
  connHost.innerHTML = conn ? '<div class="conn-err">' + esc(conn) + '</div>' : "";
}

function updateToast() {
  var toastHost = document.getElementById("toastHost");
  if (!toastHost) return;
  var value = S.toast || "";
  if (value === last.toast) return;
  last.toast = value;
  toastHost.innerHTML = value ? '<div class="toast shot-toast">' + esc(value) + '</div>' : "";
}

function renderStatusOverlay(info) {
  var mainHost = document.getElementById("mainHost");
  if (!mainHost) return;
  var html = statusOverlayHTML(info);
  if (last.mainView === "__status" && last.main === html) return;
  last.mainView = "__status";
  last.mainFp = "__status";
  last.main = html;
  last.tacLog = null;
  mainHost.innerHTML = html;
}
function render() {
  var host = document.getElementById("liveHost");
  if (!host) return;
  if (!document.getElementById("screen")) mountShell(host);
  var screen = document.getElementById("screen");
  if (!screen) return;
  var overlay = statusOverlayInfo();
  if (overlay) {
    var scls = "screen v-status";
    if (scls !== last.screenClass) { screen.className = scls; last.screenClass = scls; }
    updateStrip(true);
    var bay = document.getElementById("tbanner");
    if (bay) { bay.classList.remove("show"); bay.setAttribute("aria-hidden", "true"); }
    last.banner = "";
    renderStatusOverlay(overlay);
    updateConn();
    updateToast();
    fit();
    return;
  }
  var view = S.view;
  var nostrip = view === "journal" || view === "menu";
  var armed = !!targetingLive();
  var cls = "screen v-" + view + (nostrip ? " nostrip" : "") + (armed ? " armed" : "");
  if (cls !== last.screenClass) { screen.className = cls; last.screenClass = cls; }
  updateStrip(nostrip);
  updateDock(view);
  updateMain(view);
  updateBanner();
  updateConn();
  updateToast();
  fit();
}
var NARROW_MQ = window.matchMedia("(max-aspect-ratio: 11/10), (max-width: 900px) and (orientation: portrait)");
var lastNarrow = null;
function narrowLayout() { return !!(NARROW_MQ && NARROW_MQ.matches); }
function fit() {
  var host = document.getElementById("liveHost");
  if (!host) return;
  lastNarrow = narrowLayout();
  if (lastNarrow) {
    host.style.transform = "none";
    host.style.width = "100%";
    host.style.height = "100%";
    return;
  }
  var s = Math.min(window.innerWidth / 1920, window.innerHeight / 1080);
  host.style.transform = "scale(" + s + ")";
  host.style.width = "1920px";
  host.style.height = "1080px";
}
window.addEventListener("resize", function () {
  var was = lastNarrow;
  fit();
  if (was !== lastNarrow) render();
});
if (NARROW_MQ && NARROW_MQ.addEventListener) NARROW_MQ.addEventListener("change", function () {
  var was = lastNarrow;
  fit();
  if (was !== lastNarrow) render();
});

// ---- COMMANDS ----
var seq = 0;
function sendCommand(cmd, args, onDone) {
  if (!TOKEN) { toast("missing ?t= pairing token"); return; }
  seq += 1;
  fetch("/api/command", {
    method: "POST", cache: "no-store",
    headers: { "Content-Type": "application/json", "X-Companion-Token": TOKEN },
    body: JSON.stringify({ boot: BOOT, seq: seq, cmd: cmd, args: args || {} })
  }).then(function (r) {
    return r.json().then(function (b) { return { status: r.status, body: b }; });
  }).then(function (res) {
    if (!res.body || !res.body.ok) {
      S.armed = null;
      toast("command: " + ((res.body && (res.body.message || res.body.code)) || ("HTTP " + res.status)));
      render();
      return;
    }
    if (onDone) onDone(res.body);
    pollNow();
  }).catch(function (e) {
    S.armed = null;
    toast("command: " + e.message);
    render();
  });
}
function requestArm(kind, args, display) {
  if (!canTarget()) { toast("Targeting is not available on this screen"); return; }
  haptic("confirm");
  S.armed = Object.assign({}, display, {
    kind: kind === "item" ? "Item" : "Spell",
    member: args && args.member !== undefined ? args.member : S.active,
    age: Date.now(),
    resref: args && args.resref
  });
  if (S._armTimer) clearTimeout(S._armTimer);
  S._armTimer = setTimeout(function () { if (S.armed && Date.now() - S.armed.age > 1800 && !(SNAPSHOT && SNAPSHOT.targeting && SNAPSHOT.targeting.armed)) { S.armed = null; render(); } }, 1900);
  render();
  sendCommand("target_arm", args, function () { pollNow(); });
}
function cancelArm() {
  haptic("cancel");
  S.armed = null;
  render();
  sendCommand("target_cancel", {}, function () { pollNow(40); });
}
function pollNow(delay) {
  if (pollTimer) clearTimeout(pollTimer);
  pollTimer = setTimeout(poll, delay || 80);
}

// ---- POLL ----
var pollTimer = null;
function poll() {
  fetch(API, { cache: "no-store" }).then(function (r) {
    if (!r.ok) return r.json().then(function (b) { throw new Error((b && b.error) || ("HTTP " + r.status)); }, function () { throw new Error("HTTP " + r.status); });
    return r.json();
  }).then(function (s) {
    S.lastGood = Date.now();
    var hadError = !!S.lastError;
    S.lastError = "";
    SNAPSHOT = s;
    ingest();
    if (s.targeting && s.targeting.armed) { S.armed = null; }
    if (S.view === "spells") { ensureSpellState(member()); }
    var json = JSON.stringify(s);
    if (hadError || json !== S.lastSnapshotJson) {
      S.lastSnapshotJson = json;
      render();
    }
  }).catch(function (e) {
    S.lastError = e && e.message ? e.message : String(e);
    render();
  }).then(function () {
    if (pollTimer) clearTimeout(pollTimer);
    pollTimer = setTimeout(poll, 250);
  });
}

// ---- INTERACTIONS ----
document.addEventListener("click", function (ev) {
  var el = ev.target.closest("[data-act]");
  if (!el) return;
  var act = el.getAttribute("data-act");
  haptic("tap");
  if (act === "nav") {
    S.view = el.getAttribute("data-view");
    if (S.view === "spells") {
      var m = member();
      if (!spellsOf(m).length) {
        var caster = D.party.filter(function (p) { return spellsOf(p).length > 0; })[0];
        if (caster) S.active = caster.idx;
      }
      ensureSpellState(member());
    }
    render(); return;
  }
  if (act === "member") { S.active = Number(el.getAttribute("data-idx")) || 0; if (S.view === "spells") ensureSpellState(member()); render(); return; }
  if (act === "spell-caster") { S.active = Number(el.getAttribute("data-member")) || 0; S.spellList = null; S.spellLevel = 1; S.spellSel = null; ensureSpellState(member()); render(); return; }
  if (act === "cancel-arm") { cancelArm(); return; }
  if (act === "arm-spell") {
    var list = Number(el.getAttribute("data-list")), level = Number(el.getAttribute("data-level"));
    var resref = el.getAttribute("data-resref"), name = el.getAttribute("data-name");
    var iconS = el.getAttribute("data-icon") || resref;
    S.spellList = list; S.spellLevel = level + 1; S.spellSel = resref;
    requestArm("spell", { member: S.active, kind: "spell", list: list, level: level, resref: resref },
      { name: name, sub: casterLabel() + " · " + spellListLabel(list) + " " + (level + 1), resref: resref, iconName: iconS });
    return;
  }
  if (act === "arm-spell-detail") {
    var list2 = Number(el.getAttribute("data-list")), level2 = Number(el.getAttribute("data-level"));
    var resref2 = el.getAttribute("data-resref"), name2 = el.getAttribute("data-name");
    var iconS2 = el.getAttribute("data-icon") || resref2;
    requestArm("spell", { member: S.active, kind: "spell", list: list2, level: level2, resref: resref2 },
      { name: name2, sub: casterLabel() + " · " + spellListLabel(list2) + " " + (level2 + 1), resref: resref2, iconName: iconS2 });
    return;
  }
  if (act === "arm-item" || act === "arm-item-detail") {
    var slot = Number(el.getAttribute("data-slot")), resref3 = el.getAttribute("data-resref"), name3 = el.getAttribute("data-name");
    var iconI = el.getAttribute("data-icon") || resref3;
    requestArm("item", { member: S.active, kind: "item", slot: slot, resref: resref3 },
      { name: name3, sub: casterLabel() + " · Item · " + slotLabel(slot), resref: resref3, iconName: iconI });
    return;
  }
  if (act === "select-spell") { S.spellSel = el.getAttribute("data-resref"); render(); return; }
  if (act === "spell-list") { S.spellList = Number(el.getAttribute("data-list")); S.spellLevel = 1; S.spellSel = null; ensureSpellState(member()); render(); return; }
  if (act === "spell-level") {
    var lv = Number(el.getAttribute("data-lvl"));
    var m2 = member();
    if (spellsOf(m2).some(function (sp) { return sp.list === S.spellList && sp.level + 1 === lv; })) {
)HTML" + R"HTML(      S.spellLevel = lv; S.spellSel = null; ensureSpellState(m2); render();
    }
    return;
  }
  if (act === "party-tab") { S.partyTab = el.getAttribute("data-tab"); render(); return; }
  if (act === "select-item") { S.gearSel = el.getAttribute("data-key"); render(); return; }
  if (act === "gear-filter") { S.gearFilter = el.getAttribute("data-filter"); render(); return; }
  if (act === "map-zoom") {
    var d = el.getAttribute("data-d");
    if (d === "in") S.mapZoom = Math.min(1.8, +(S.mapZoom + 0.35).toFixed(2));
    else if (d === "out") S.mapZoom = Math.max(1, +(S.mapZoom - 0.35).toFixed(2));
    else S.mapZoom = 1;
    render(); return;
  }
  if (act === "map-globe") { S.mapGlobe = !S.mapGlobe; S.mapCalloutClosed = false; S.mapSel = null; render(); return; }
  if (act === "map-callout-close") { S.mapCalloutClosed = true; render(); return; }
  if (act === "map-enemy") { S.mapSel = "enemy:" + el.getAttribute("data-idx"); S.mapGlobe = false; S.mapCalloutClosed = false; render(); return; }
  if (act === "tac-select") { S.tacticsSel = Number(el.getAttribute("data-idx")); render(); return; }
  if (act === "journal-filter") {
    S.journalFilter = el.getAttribute("data-f");
    render(); return;
  }
  if (act === "journal-sel") { S.journalSel = el.getAttribute("data-key"); render(); return; }
  if (act === "action") {
    var id = el.getAttribute("data-id");
    S.actionActive = id;
    toast(el.getAttribute("data-msg") || "TV-side action");
    render(); return;
  }
  if (act === "cmd-toast") { toast(el.getAttribute("data-msg") || "Read-only companion"); render(); return; }
});
var jsearchTimer = null;
document.addEventListener("input", function (ev) {
  if (ev.target && ev.target.id === "jsearchLive") {
    S.journalSearch = ev.target.value;
    if (jsearchTimer) clearTimeout(jsearchTimer);
    jsearchTimer = setTimeout(function () { jsearchTimer = null; render(); }, 150);
  }
});
document.addEventListener("keydown", function (ev) {
  if (ev.target && ev.target.id === "jsearchLive" && ev.key === "Enter") {
    S.journalSearch = ev.target.value;
    if (jsearchTimer) { clearTimeout(jsearchTimer); jsearchTimer = null; }
    render();
  }
});

(function init() {
  var q = new URLSearchParams(location.search);
  S.view = q.get("view") || "map";
  if (["map", "party", "gear", "spells", "tactics", "journal", "menu"].indexOf(S.view) < 0) S.view = "map";
  if (q.has("member")) S.active = Math.max(0, Number(q.get("member")) || 0);
  ingest();
  fit();
  render();
  poll();
})();

</script>
</body>
</html>
)HTML";
    }

}

const std::string& WebAppHtml()
{
    static const std::string html = BuildWebApp();
    return html;
}

}
