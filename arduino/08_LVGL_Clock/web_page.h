#pragma once

static const char CLOCK_WEB_PAGE[] PROGMEM = R"HTML(
<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
  <title>AMOLED Clock</title>
  <style>
    :root{color-scheme:dark;--bg:#000;--card:#0b0b0b;--line:#303030;--text:#fff;--muted:#aaa}
    *{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:15px/1.45 system-ui,-apple-system,"Segoe UI",sans-serif}
    main{width:min(100%,520px);margin:auto;padding:16px 14px 30px}header{display:flex;align-items:center;justify-content:space-between;margin:2px 2px 14px}
    h1{font-size:22px;margin:0}.state{font-size:12px;color:var(--muted);max-width:55%;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
    .card{background:var(--card);border:1px solid var(--line);border-radius:16px;padding:14px;margin:12px 0}h2{font-size:17px;margin:0 0 12px}
    input,select,button{width:100%;border:1px solid #3a3a3a;border-radius:10px;background:#050505;color:var(--text);padding:11px 12px;font-size:15px}
    button{border:1px solid #fff;background:#fff;color:#000;font-weight:700;cursor:pointer}button:disabled{opacity:.45}.danger,.ghost{background:#151515;color:#fff;border-color:#444}
    label{display:block;color:#ddd;font-size:13px;margin:10px 0 5px}.row{display:grid;grid-template-columns:1fr 1fr;gap:8px}.modes button{background:#151515;color:#fff;border-color:#444}.modes button.active{background:#fff;color:#000;border-color:#fff}
    .crop{position:relative;width:min(100%,420px);aspect-ratio:1;margin:12px auto;background:#000;border-radius:12px;overflow:hidden;touch-action:none}
    .crop:after{content:"";position:absolute;inset:0;pointer-events:none;border:2px solid #d9f3ffb8;border-radius:12px;box-shadow:inset 0 0 0 1px #0008}
    canvas{display:block;width:100%;height:100%;background:#000}.zoomline{display:grid;grid-template-columns:auto 1fr 48px;align-items:center;gap:10px;margin:10px 0}.zoomline input{padding:0}.zoomline output{text-align:right;color:var(--muted);font-size:13px}
    .hint{color:var(--muted);font-size:12px;margin:8px 0}.msg{min-height:21px;color:#fff;font-size:13px;margin-top:8px}progress{width:100%;height:8px;margin-top:10px}
    .check{display:flex;align-items:center;gap:9px;margin:10px 0 4px}.check input{width:20px;height:20px;margin:0;accent-color:#fff}.check span{font-size:14px;color:#eee}
    .personal-actions{margin-top:12px}.personal-record{display:flex;align-items:center;gap:8px;border-bottom:1px solid var(--line);padding:8px 0}.personal-record span{flex:1;overflow-wrap:anywhere}.personal-record button{width:auto;padding:6px 10px}.date-row{grid-template-columns:repeat(3,1fr)}.quote-preview{white-space:pre-wrap;overflow-wrap:anywhere}
    details summary{cursor:pointer;font-weight:700;font-size:16px}details[open] summary{margin-bottom:10px}
    .photo-grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px;margin:12px 0}
    .photo-card{overflow:hidden;border:1px solid var(--line);border-radius:12px;padding:8px}
    .photo-card[data-current="true"]{border-color:#aebdc7}
    .photo-open{display:block;padding:0;overflow:hidden;border:0;border-radius:7px;background:#151515}
    .photo-open canvas{aspect-ratio:1;height:auto}.photo-name{display:block;margin:6px 0;overflow-wrap:anywhere}
    .photo-card .row{gap:5px}.photo-card .row button{padding:7px 3px;font-size:12px}.photo-use{grid-column:1/-1}
    .photo-dialog{width:min(calc(100% - 24px),520px);max-height:calc(100% - 24px);padding:14px;border:1px solid var(--line);border-radius:16px;background:var(--card);color:var(--text)}
    .photo-dialog::backdrop{background:#000b}.photo-dialog canvas{aspect-ratio:1;height:auto;margin:10px 0}.photo-dialog h2{margin:0;overflow-wrap:anywhere}
  </style>
</head>
<body>
<main>
  <header><h1>AMOLED Clock</h1><div id="state" class="state">正在连接设备…</div></header>

  <details id="photoAlbum" class="card">
    <summary>设备相册</summary>
    <div class="row">
      <button id="refreshAlbum" class="ghost" type="button">刷新相册</button>
      <button id="clear" class="danger" type="button" disabled>清空相册</button>
    </div>
    <div id="photoGrid" class="photo-grid"></div>
    <p id="photoAlbumMsg" class="hint" role="status"></p>
  </details>
  <dialog id="photoDialog" class="photo-dialog" aria-labelledby="photoPreviewName">
    <h2 id="photoPreviewName">照片预览</h2>
    <canvas id="photoPreview" width="480" height="480" aria-label="照片预览"></canvas>
    <p id="photoPreviewMsg" class="hint" role="status"></p>
    <form method="dialog"><button type="submit" class="ghost">关闭预览</button></form>
  </dialog>

  <section class="card">
    <h2>背景图片</h2>
    <input id="file" type="file" accept="image/*">
    <div class="row modes" style="margin-top:10px">
      <button type="button" data-mode="cover" class="active">裁剪填满</button>
      <button type="button" data-mode="contain">完整 / 黑边</button>
    </div>
    <div id="crop" class="crop"><canvas id="preview" width="480" height="480"></canvas></div>
    <div class="zoomline"><span>缩放</span><input id="zoom" type="range" min="100" max="400" value="100"><output id="zoomValue">100%</output></div>
    <button id="reset" class="ghost" type="button">复位位置</button>
    <p class="hint">拖动图片调整位置。方框内就是最终的 480×480 画面；“完整/黑边”会用黑色补齐空白。</p>
    <progress id="progress" value="0" max="100"></progress>
    <button id="upload" type="button" disabled>上传图片</button>
    <div id="msg" class="msg"></div>
  </section>

  <section class="card">
    <h2>背景自动切换</h2>
    <div class="row">
      <div>
        <label class="check"><input id="albumAuto" type="checkbox"><span>相册自动切换</span></label>
        <label for="albumMinutes">相册间隔（分钟）</label>
        <input id="albumMinutes" type="number" min="1" max="1440" value="30">
        <label for="albumLimit">相册图片上限（1–20）</label>
        <input id="albumLimit" type="number" min="1" max="20" value="20">
        <p id="albumState" class="hint">当前 0 张，最多保存 20 张。</p>
      </div>
      <div>
        <label class="check"><input id="weatherFollow" type="checkbox" checked><span>壁纸跟随天气</span></label>
        <label class="check"><input id="weatherAuto" type="checkbox"><span>天气壁纸自动切换</span></label>
        <label for="weatherMinutes">天气间隔（分钟）</label>
        <input id="weatherMinutes" type="number" min="1" max="1440" value="30">
      </div>
    </div>
    <p class="hint">“壁纸跟随天气”控制天气和昼夜变化是否切换场景；关闭后会记住手动选择的壁纸。两组定时切换互相独立。</p>
    <button id="saveBackgroundSwitch" type="button">保存自动切换设置</button>
    <div id="backgroundSwitchMsg" class="msg"></div>
  </section>

  <section class="card">
    <h2>天气服务</h2>
    <label for="weatherHost">QWeather API Host</label>
    <input id="weatherHost" maxlength="96" placeholder="abc123.re.qweatherapi.com">
    <label for="weatherKey">API Key</label>
    <input id="weatherKey" type="password" maxlength="128" autocomplete="off">
    <label class="check"><input id="weatherAutoLocation" type="checkbox"><span>使用公网 IP 自动定位</span></label>
    <div class="row">
      <div><label for="weatherLatitude">纬度</label><input id="weatherLatitude" inputmode="decimal" placeholder="39.92"></div>
      <div><label for="weatherLongitude">经度</label><input id="weatherLongitude" inputmode="decimal" placeholder="116.41"></div>
    </div>
    <p id="weatherLocationState" class="hint">自动定位时，经纬度作为定位失败后的后备地址。</p>
    <p class="hint">API Host 不要填写 https://。设备将获取当前天气和三日预报。</p>
    <button id="saveWeather" type="button">保存天气配置</button>
    <div id="weatherMsg" class="msg"></div>
    <form id="musicUploadForm">
      <label for="musicUploadFiles">上传音乐与歌词到 TF 卡</label>
      <input id="musicUploadFiles" type="file" accept=".mp3,.wav,.lrc" multiple required>
      <p class="hint">文件名用英文字母、数字、点、下划线或连字符。音乐和 UTF-8 歌词使用相同的主文件名，例如 song.mp3 和 song.lrc。单个文件最大 32 MiB。上传前停止播放。</p>
      <button type="submit">上传音乐和歌词</button>
      <div id="musicUploadMsg" class="msg" role="status"></div>
    </form>
    <form id="videoUploadForm">
      <label for="videoUploadFiles">上传视频到 TF 卡</label>
      <input id="videoUploadFiles" type="file" accept=".mjpeg,.wav" multiple required>
      <p class="hint">选择设备转换工具生成的 480 × 360 MJPEG 和可选的同名 WAV，单个文件最大 32 MiB。上传前退出媒体播放。</p>
      <button type="submit">上传视频和音频</button>
      <div id="videoUploadMsg" class="msg" role="status"></div>
    </form>
    <form id="wallpaperForm">
      <label for="wallpaperScene">上传动态壁纸到 TF 卡</label>
      <select id="wallpaperScene"><option value="clear">晴</option><option value="cloudy">多云</option><option value="overcast">阴</option><option value="rain">雨</option><option value="thunder">雷雨</option><option value="snow">雪</option><option value="fog">雾</option><option value="haze">霾</option><option value="sand">沙尘</option><option value="night">夜间</option></select>
      <label class="check"><input id="wallpaperRotated" type="checkbox"><span>竖版配对文件（360 × 480，须与横版同名）</span></label>
      <input id="wallpaperFile" type="file" accept=".jwp" required>
      <p class="hint">支持 JWP。横版 480 × 360，单个文件最大 32 MiB。上传前请退出视频和壁纸页面并暂停音乐。</p>
      <button type="submit">上传到 TF 卡</button>
      <div id="wallpaperMsg" class="msg" role="status"></div>
    </form>
  </section>

  <section class="card">
    <h2>时间字体</h2>
    <select id="clockFont">
      <option value="0">Montserrat（默认）</option>
      <option value="1">Kameron</option>
      <option value="2">Silkscreen</option>
      <option value="3">DotGothic16</option>
    </select>
    <p class="hint">仅更改主页面和待机页面的时间字体，字号均为 48px。</p>
    <div id="fontMsg" class="msg"></div>
  </section>

  <section class="card">
    <h2>闲置与低功耗睡眠</h2>
    <label class="check"><input id="idleEnabled" type="checkbox"><span>无操作时自动进入待机</span></label>
    <label class="check"><input id="sleepShowTime" type="checkbox" checked><span>低功耗睡眠时显示时间</span></label>
    <label for="idleMinutes">无操作后进入待机（分钟）</label>
    <input id="idleMinutes" type="number" min="1" max="1440" step="1" value="15" inputmode="numeric">
    <div class="row">
      <div><label for="nightStart">夜间开始</label><input id="nightStart" type="time" value="00:00"></div>
      <div><label for="nightEnd">夜间结束</label><input id="nightEnd" type="time" value="08:00"></div>
    </div>
    <p class="hint">关闭“休眠时显示时间”后，AMOLED 会进入硬件睡眠；无闹钟时 ESP32 也不再按分钟定时唤醒，可进一步降低待机功耗。</p>
    <button id="saveSleep" type="button">保存闲置设置</button>
    <div id="sleepMsg" class="msg"></div>
  </section>

  <details class="card" id="desktopPanel" open>
    <summary>待机桌面与电池</summary>
    <div id="desktopBattery" class="hint" aria-live="polite">正在读取电源信息…</div>
    <form id="desktopForm">
      <label for="desktopStandby">待机画面</label>
      <select id="desktopStandby" name="standby"><option value="0">指针时钟</option><option value="1">天气</option><option value="2">小智 AI</option></select>
      <label for="standbyBrightness">待机亮度 <output id="standbyBrightnessValue" for="standbyBrightness">25%</output></label>
      <input id="standbyBrightness" name="brightness" type="range" min="10" max="100" step="1" value="25">
      <p class="hint">数字时钟和天气壁纸也使用此亮度。夜间自动降到设置值的 60%。</p>
      <label for="desktopTheme">指针表盘主题</label>
      <select id="desktopTheme" name="theme"><option value="0">科技感</option><option value="1">动漫感</option><option value="2">简约感</option></select>
      <label for="desktopSleepAfter">进入待机后，多久进入低功耗睡眠（分钟）</label>
      <input id="desktopSleepAfter" name="sleepAfter" type="number" min="0" max="1440" step="1" required>
      <p class="hint">0 表示持续显示待机画面。桌面短按 PWR 可立即进入低功耗睡眠。</p>
      <label class="check"><input id="desktopSaver" type="checkbox"><span>低电量自动省电</span></label>
      <p class="hint">电池供电时，持续低至 5% 或以下会进入息屏睡眠。</p>
      <button class="personal-actions" type="submit">保存待机和电池设置</button>
    </form>
    <div id="desktopMsg" class="msg" aria-live="polite"></div>
  </details>

  <details class="card">
    <summary>日历</summary>
    <p class="hint">日历显示阳历。生日可按阳历、农历或农历闰月每年匹配。农历数据覆盖 2024 至 2050 年。</p>
    <label class="check"><input id="birthdayChime" type="checkbox"><span>生日当天响铃提醒</span></label>
    <label for="birthdayReminderTime">生日提醒时间</label>
    <input id="birthdayReminderTime" type="time" value="09:00">
    <div id="birthdayList"></div>
    <form id="birthdayForm">
      <label for="birthdayKind">记录类型</label>
      <select id="birthdayKind" name="kind"><option value="0">一次性事件</option><option value="1">阳历生日</option><option value="2">农历生日</option><option value="3">农历闰月生日</option></select>
      <div class="row date-row">
        <div id="birthdayYearRow"><label for="birthdayYear">年</label><input id="birthdayYear" name="year" type="number" min="1901" max="2100" required></div>
        <div><label for="birthdayMonth">月</label><input id="birthdayMonth" name="month" type="number" min="1" max="12" required></div>
        <div><label for="birthdayDay">日</label><input id="birthdayDay" name="day" type="number" min="1" max="31" required></div>
      </div>
      <label for="birthdayTitle">标题或姓名</label>
      <input id="birthdayTitle" name="title" maxlength="54" required>
      <label for="birthdayMessage">备注</label>
      <input id="birthdayMessage" name="message" maxlength="120">
      <div class="row personal-actions"><button id="birthdaySubmit" type="submit">添加记录</button><button id="birthdayReset" class="ghost" type="button">清空表单</button></div>
    </form>
    <div id="birthdayMessageBox" class="msg" aria-live="polite"></div>
  </details>

  <details class="card">
    <summary>每日一言</summary>
    <p class="hint">留空恢复默认励志诗词接口，断网时使用缓存或本地语录。支持 GET 接口的纯文本和 JSON。JSON 字段可写 data.content，数组可写 0.q。</p>
    <form id="quoteForm">
      <label for="quoteUrl">API 地址</label>
      <input id="quoteUrl" name="url" type="url" maxlength="288" placeholder="https://v1.hitokoto.cn/">
      <div class="row">
        <div><label for="quoteField">正文 JSON 字段</label><input id="quoteField" name="field" maxlength="64" placeholder="自动识别"></div>
        <div><label for="quoteAuthor">作者 JSON 字段</label><input id="quoteAuthor" name="authorField" maxlength="64" placeholder="自动识别"></div>
      </div>
      <label for="quoteToken">Bearer 令牌（可选）</label>
      <input id="quoteToken" name="token" type="password" maxlength="160" autocomplete="new-password">
      <label class="check"><input id="quoteClearToken" name="clearToken" type="checkbox"><span>删除已保存的令牌</span></label>
      <div class="row personal-actions"><button type="submit">保存接口</button><button id="quoteRefresh" class="ghost" type="button">刷新语录</button></div>
    </form>
    <div id="quoteState" class="msg" aria-live="polite"></div>
    <p id="quotePreview" class="hint quote-preview"></p>
  </details>

  <details class="card">
    <summary>小智 AI</summary>
    <p class="hint">默认使用小智绑定服务。自建服务可填写 WebSocket 地址和协议版本。</p>
    <form id="xiaozhiForm">
      <label for="xiaozhiUrl">WebSocket 地址</label>
      <input id="xiaozhiUrl" name="url" type="url" maxlength="288" placeholder="留空使用小智绑定服务">
      <label for="xiaozhiVersion">WebSocket 协议版本</label>
      <select id="xiaozhiVersion" name="version"><option value="1">1 · 原始 Opus</option><option value="2">2</option><option value="3">3</option></select>
      <label for="xiaozhiToken">访问令牌（可选）</label>
      <input id="xiaozhiToken" name="token" type="password" maxlength="192" autocomplete="new-password">
      <label class="check"><input name="clearToken" type="checkbox"><span>删除已保存的令牌</span></label>
      <button class="personal-actions" type="submit">保存小智设置</button>
    </form>
    <div id="xiaozhiMsg" class="msg" aria-live="polite"></div>
  </details>

  <details class="card">
    <summary>Wi-Fi 与时区</summary>
    <form id="networkForm">
      <label class="check"><input id="wifiEnabled" type="checkbox"><span>连接 Wi-Fi</span></label>
      <label class="check"><input id="hotspotEnabled" type="checkbox"><span>开启免密码热点</span></label>
      <p id="hotspotState" class="hint"></p>
      <button id="saveNetwork" type="submit" disabled>保存网络开关</button>
      <div id="networkMsg" class="msg" aria-live="polite"></div>
    </form>
    <form method="post" action="/save">
      <label for="ssid">Wi-Fi 名称</label>
      <input id="ssid" name="ssid" maxlength="32" required autocomplete="off" placeholder="仅支持 2.4GHz">
      <button id="scanNearbyWifi" class="ghost" type="button">扫描附近 Wi-Fi</button>
      <label for="nearbyWifi">选择网络</label>
      <select id="nearbyWifi" disabled><option value="">请先扫描或手动输入</option></select>
      <div id="wifiScanMsg" class="msg" role="status"></div>
      <label for="password">Wi-Fi 密码</label>
      <input id="password" name="password" type="password" maxlength="64" autocomplete="new-password">
      <label for="tz">POSIX 时区</label>
      <input id="tz" name="tz" maxlength="63" value="CST-8" required>
      <p class="hint">中国大陆使用 CST-8。保存后设备将重启，并按网络开关恢复连接。</p>
      <button type="submit">保存并重启</button>
    </form>
  </details>
</main>

<script>
const $=s=>document.querySelector(s);
const canvas=$('#preview'),ctx=canvas.getContext('2d',{alpha:false,willReadFrequently:true});
const fileInput=$('#file'),zoomInput=$('#zoom'),zoomValue=$('#zoomValue');
const uploadButton=$('#upload'),msg=$('#msg'),progress=$('#progress');
const fontSelect=$('#clockFont'),fontMsg=$('#fontMsg');
const idleEnabled=$('#idleEnabled'),sleepShowTime=$('#sleepShowTime'),idleMinutes=$('#idleMinutes'),nightStart=$('#nightStart'),nightEnd=$('#nightEnd'),sleepMsg=$('#sleepMsg');
const albumAuto=$('#albumAuto'),albumMinutes=$('#albumMinutes'),albumLimit=$('#albumLimit'),albumState=$('#albumState'),weatherFollow=$('#weatherFollow'),weatherAuto=$('#weatherAuto'),weatherMinutes=$('#weatherMinutes');
const weatherHost=$('#weatherHost'),weatherKey=$('#weatherKey'),weatherAutoLocation=$('#weatherAutoLocation');
let weatherFormDirty=false;
for(const field of [weatherHost,weatherKey,weatherAutoLocation])
  field.addEventListener("input",()=>{weatherFormDirty=true});
const weatherLatitude=$('#weatherLatitude'),weatherLongitude=$('#weatherLongitude'),weatherLocationState=$('#weatherLocationState');
for(const field of [weatherLatitude,weatherLongitude])
  field.addEventListener("input",()=>{weatherFormDirty=true});
let source=null,mode='cover',zoom=1,offsetX=0,offsetY=0,drag=null;

async function decodeImage(file){
  if('createImageBitmap' in window){
    const image=await createImageBitmap(file);
    return{image,width:image.width,height:image.height,close:()=>image.close()};
  }
  const url=URL.createObjectURL(file);
  const image=new Image();
  await new Promise((resolve,reject)=>{image.onload=resolve;image.onerror=()=>reject(new Error('图片解码失败'));image.src=url});
  return{image,width:image.naturalWidth,height:image.naturalHeight,close:()=>URL.revokeObjectURL(url)};
}

function baseScale(){
  if(!source)return 1;
  const sx=480/source.width,sy=480/source.height;
  return mode==='cover'?Math.max(sx,sy):Math.min(sx,sy);
}

function clampPosition(){
  if(!source)return;
  const w=source.width*baseScale()*zoom,h=source.height*baseScale()*zoom;
  if(mode==='cover'){
    offsetX=Math.max(-(w-480)/2,Math.min((w-480)/2,offsetX));
    offsetY=Math.max(-(h-480)/2,Math.min((h-480)/2,offsetY));
  }else{
    const maxX=Math.max(40,(w+480)/2-40),maxY=Math.max(40,(h+480)/2-40);
    offsetX=Math.max(-maxX,Math.min(maxX,offsetX));
    offsetY=Math.max(-maxY,Math.min(maxY,offsetY));
  }
}

function render(){
  ctx.fillStyle='#000';ctx.fillRect(0,0,480,480);
  if(!source)return;
  clampPosition();
  const scale=baseScale()*zoom,w=source.width*scale,h=source.height*scale;
  ctx.imageSmoothingEnabled=true;ctx.imageSmoothingQuality='high';
  ctx.drawImage(source.image,240-w/2+offsetX,240-h/2+offsetY,w,h);
}

function resetView(){zoom=1;offsetX=0;offsetY=0;zoomInput.value=100;zoomValue.value='100%';render()}

fileInput.addEventListener('change',async()=>{
  const file=fileInput.files[0];if(!file)return;
  msg.textContent='正在读取图片…';uploadButton.disabled=true;
  try{if(source)source.close();source=await decodeImage(file);resetView();uploadButton.disabled=false;msg.textContent='拖动或缩放后上传';}
  catch(e){source=null;msg.textContent=e.message||'无法读取图片'}
});

document.querySelectorAll('[data-mode]').forEach(button=>button.addEventListener('click',()=>{
  mode=button.dataset.mode;
  document.querySelectorAll('[data-mode]').forEach(x=>x.classList.toggle('active',x===button));
  resetView();
}));

zoomInput.addEventListener('input',()=>{zoom=Number(zoomInput.value)/100;zoomValue.value=zoomInput.value+'%';render()});
$('#reset').addEventListener('click',resetView);

function point(event){const r=canvas.getBoundingClientRect();return{x:(event.clientX-r.left)*480/r.width,y:(event.clientY-r.top)*480/r.height}}
$('#crop').addEventListener('pointerdown',event=>{if(!source)return;const p=point(event);drag={x:p.x,y:p.y,ox:offsetX,oy:offsetY};event.currentTarget.setPointerCapture(event.pointerId)});
$('#crop').addEventListener('pointermove',event=>{if(!drag)return;const p=point(event);offsetX=drag.ox+p.x-drag.x;offsetY=drag.oy+p.y-drag.y;render()});
['pointerup','pointercancel'].forEach(name=>$('#crop').addEventListener(name,()=>{drag=null}));

function toRgb565(){
  const rgba=ctx.getImageData(0,0,480,480).data,out=new Uint8Array(480*480*2);
  for(let i=0,j=0;i<rgba.length;i+=4,j+=2){const value=((rgba[i]&0xf8)<<8)|((rgba[i+1]&0xfc)<<3)|(rgba[i+2]>>3);out[j]=value&255;out[j+1]=value>>8}
  return out;
}

uploadButton.addEventListener('click',()=>{
  if(!source)return;
  const originalName=fileInput.files[0]?.name||'';
  const name=Array.from(originalName.replace(/\.[^.]+$/,'').trim()).slice(0,32).join('');
  msg.textContent='正在转换并上传…';progress.value=0;uploadButton.disabled=true;
  setTimeout(()=>{
    const form=new FormData();form.append('image',new Blob([toRgb565()],{type:'application/octet-stream'}),'clock.rgb565');
    const xhr=new XMLHttpRequest();xhr.open('POST','/upload'+(name?'?'+new URLSearchParams({name}):''));
    xhr.upload.onprogress=e=>{if(e.lengthComputable)progress.value=Math.round(e.loaded*100/e.total)};
    xhr.onload=()=>{uploadButton.disabled=false;msg.textContent=xhr.status===200?'上传成功，屏幕即将刷新':'上传失败：'+xhr.responseText;if(xhr.status===200&&photoAlbum.open)refreshAlbum();refreshStatus()};
    xhr.onerror=()=>{uploadButton.disabled=false;msg.textContent='上传连接中断'};xhr.send(form);
  },30);
});

const photoAlbum=$('#photoAlbum'),photoGrid=$('#photoGrid'),photoAlbumMsg=$('#photoAlbumMsg');
const clearAlbumButton=$('#clear'),photoDialog=$('#photoDialog'),photoPreview=$('#photoPreview');
let albumRevision=null,albumRequest=0,albumLoading=false,previewAbort=null,thumbnailQueue=Promise.resolve();
const thumbnails=new Map();

async function drawAlbumPhoto(canvas,photo,size,signal){
  const query=new URLSearchParams({slot:photo.slot,token:photo.token,size});
  const response=await fetch('/album-photo?'+query,{cache:'no-store',signal});
  if(!response.ok)throw Error('照片暂时无法读取');
  const raw=await response.arrayBuffer(),width=canvas.width,height=canvas.height;
  if(raw.byteLength!==width*height*2)throw Error('照片数据不完整');
  const pixels=new DataView(raw),context=canvas.getContext('2d',{alpha:false});
  const output=context.createImageData(width,height);
  for(let i=0;i<width*height;i++){
    const value=pixels.getUint16(i*2,true);
    const r=value>>11,g=(value>>5)&63,b=value&31;
    output.data[i*4]=(r<<3)|(r>>2);
    output.data[i*4+1]=(g<<2)|(g>>4);
    output.data[i*4+2]=(b<<3)|(b>>2);
    output.data[i*4+3]=255;
  }
  if(!signal?.aborted)context.putImageData(output,0,0);
}

function queueAlbumThumbnail(canvas){
  if(canvas.dataset.loading||canvas.dataset.loaded)return;
  canvas.dataset.loading='1';
  thumbnailQueue=thumbnailQueue.then(async()=>{
    try{
      if(!canvas.isConnected||!photoAlbum.open)return;
      await drawAlbumPhoto(canvas,canvas.albumPhoto,'thumb');
      canvas.dataset.loaded='1';
    }catch{canvas.title='缩略图暂时无法读取'}finally{delete canvas.dataset.loading}
  });
}
const thumbnailObserver='IntersectionObserver' in window?new IntersectionObserver(entries=>{
  for(const entry of entries)if(entry.isIntersecting)queueAlbumThumbnail(entry.target);
},{rootMargin:'100px'}):null;

async function openAlbumPhoto(photo){
  previewAbort?.abort();
  const request=new AbortController();
  previewAbort=request;
  $('#photoPreviewName').textContent=photo.name;
  $('#photoPreviewMsg').textContent='正在读取照片…';
  photoPreview.getContext('2d',{alpha:false}).clearRect(0,0,photoPreview.width,photoPreview.height);
  if(!photoDialog.open)photoDialog.showModal();
  try{
    await drawAlbumPhoto(photoPreview,photo,'full',request.signal);
    if(!request.signal.aborted)$('#photoPreviewMsg').textContent='';
  }catch(error){
    if(!request.signal.aborted)$('#photoPreviewMsg').textContent=error.message;
  }
}
photoDialog.addEventListener('close',()=>previewAbort?.abort());

function renderPhotoAlbum(data){
  albumRevision=data.revision;
  clearAlbumButton.disabled=!data.photos.length;
  const cards=document.createDocumentFragment(),keys=new Set();
  for(const photo of data.photos){
    const key=String(photo.token);
    keys.add(key);
    const card=document.createElement('article');card.className='photo-card';card.dataset.current=String(photo.current);
    const open=document.createElement('button');open.className='photo-open';open.type='button';
    open.setAttribute('aria-label','预览 '+photo.name);open.onclick=()=>openAlbumPhoto(photo);
    let thumbnail=thumbnails.get(key);
    if(!thumbnail){
      thumbnail=document.createElement('canvas');thumbnail.width=80;thumbnail.height=80;
      thumbnail.albumPhoto=photo;
      thumbnails.set(key,thumbnail);
    }
    open.append(thumbnail);
    const name=document.createElement('strong');name.className='photo-name';name.textContent=photo.name;
    const actions=document.createElement('div');actions.className='row';
    const select=document.createElement('button');select.type='button';select.className='ghost photo-use';
    select.textContent=photo.current?'当前背景':'设为背景';select.disabled=photo.current;
    select.onclick=()=>changeAlbumPhoto(photo,'select');
    const rename=document.createElement('button');rename.type='button';rename.className='ghost';rename.textContent='重命名';
    rename.onclick=()=>{
      const name=prompt('输入照片名称（最多 32 字）',photo.name);
      if(name===null)return;
      const cleaned=name.trim();
      if(!cleaned||Array.from(cleaned).length>32){photoAlbumMsg.textContent='请输入 32 字以内的名称';return}
      if(cleaned!==photo.name)changeAlbumPhoto(photo,'rename',cleaned);
    };
    const remove=document.createElement('button');remove.type='button';remove.className='danger';remove.textContent='删除';
    remove.onclick=()=>{if(confirm('确定删除“'+photo.name+'”？此操作不可撤销。'))changeAlbumPhoto(photo,'delete')};
    actions.append(select,rename,remove);card.append(open,name,actions);cards.append(card);
  }
  for(const [key,canvas] of thumbnails){
    if(!keys.has(key)){thumbnailObserver?.unobserve(canvas);thumbnails.delete(key)}
  }
  photoGrid.replaceChildren(cards);
  for(const thumbnail of thumbnails.values()){
    if(thumbnailObserver)thumbnailObserver.observe(thumbnail);
    else queueAlbumThumbnail(thumbnail);
  }
  if(!data.photos.length)photoAlbumMsg.textContent='设备相册为空。';
}

async function refreshAlbum(){
  const request=++albumRequest;
  albumLoading=true;
  try{
    const data=await personalRequest('/album');
    if(request!==albumRequest)return;
    photoAlbumMsg.textContent='';
    renderPhotoAlbum(data);
  }catch(error){
    if(request===albumRequest)photoAlbumMsg.textContent=error.message||'无法读取设备相册';
  }finally{
    if(request===albumRequest)albumLoading=false;
  }
}

async function changeAlbumPhoto(photo,operation,name=''){
  try{
    const data=await personalRequest('/album',new URLSearchParams({slot:photo.slot,token:photo.token,operation,name}));
    ++albumRequest;albumLoading=false;
    photoAlbumMsg.textContent=operation==='rename'?'名称已保存':operation==='delete'?'照片已删除':'背景已更新';
    renderPhotoAlbum(data);refreshStatus();
  }catch(error){
    if(error.status===409)await refreshAlbum();
    photoAlbumMsg.textContent=error.message||'照片操作失败';
  }
}

photoAlbum.addEventListener('toggle',()=>{if(photoAlbum.open)refreshAlbum()});
$('#refreshAlbum').addEventListener('click',refreshAlbum);
clearAlbumButton.addEventListener('click',async()=>{
  if(!confirm('确定清空设备中的全部相册图片？此操作不可撤销。'))return;
  clearAlbumButton.disabled=true;
  try{
    const response=await fetch('/clear-image',{method:'POST'});
    const text=await response.text();
    await refreshAlbum();
    photoAlbumMsg.textContent=text;
    refreshStatus();
  }catch{
    clearAlbumButton.disabled=false;
    photoAlbumMsg.textContent='删除失败：连接中断';
  }
});

fontSelect.addEventListener('change',async()=>{
  fontSelect.disabled=true;fontMsg.textContent='正在切换字体…';
  try{
    const response=await fetch('/font',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({font:fontSelect.value})});
    const text=await response.text();if(!response.ok)throw new Error(text);
    fontMsg.textContent=text;
  }catch(e){fontMsg.textContent=e.message||'字体切换失败'}
  finally{fontSelect.disabled=false}
});

$('#saveSleep').addEventListener('click',async()=>{
  const button=$('#saveSleep');button.disabled=true;sleepMsg.textContent='正在保存…';
  try{
    const response=await fetch('/sleep-settings',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({idle_enabled:idleEnabled.checked?'1':'0',show_time:sleepShowTime.checked?'1':'0',idle_minutes:idleMinutes.value,night_start:nightStart.value,night_end:nightEnd.value})});
    const text=await response.text();if(!response.ok)throw new Error(text);sleepMsg.textContent=text;
  }catch(e){sleepMsg.textContent=e.message||'保存失败'}
  finally{button.disabled=false}
});

let networkFormDirty=false;
$('#networkForm').addEventListener('change',()=>{networkFormDirty=true});
$('#networkForm').addEventListener('submit',async event=>{
  event.preventDefault();
  const button=$('#saveNetwork'),output=$('#networkMsg');
  button.disabled=true;
  output.textContent='正在保存…';
  try{
    const body=new URLSearchParams({wifi:$('#wifiEnabled').checked?'1':'0',hotspot:$('#hotspotEnabled').checked?'1':'0'});
    const response=await fetch('/network-settings',{method:'POST',body});
    const message=await response.text();
    if(!response.ok)throw new Error(message);
    output.textContent=message;
    setTimeout(()=>{networkFormDirty=false;refreshStatus()},350);
  }catch(error){output.textContent=error.message||'保存失败';button.disabled=false}
});

$('#saveBackgroundSwitch').addEventListener('click',async()=>{
  const button=$('#saveBackgroundSwitch'),output=$('#backgroundSwitchMsg');button.disabled=true;output.textContent='正在保存…';
  try{
    const body=new URLSearchParams({album_auto:albumAuto.checked?'1':'0',album_minutes:albumMinutes.value,album_limit:albumLimit.value,weather_follow:weatherFollow.checked?'1':'0',weather_auto:weatherAuto.checked?'1':'0',weather_minutes:weatherMinutes.value});
    const response=await fetch('/background-switch',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
    const text=await response.text();if(!response.ok)throw new Error(text);output.textContent=text;
  }catch(e){output.textContent=e.message||'保存失败'}finally{button.disabled=false}
});

$('#saveWeather').addEventListener('click',async()=>{
  const button=$('#saveWeather');button.disabled=true;$('#weatherMsg').textContent='正在保存…';
  try{
    const body=new URLSearchParams({host:weatherHost.value,key:weatherKey.value,auto_location:weatherAutoLocation.checked?'1':'0',latitude:weatherLatitude.value,longitude:weatherLongitude.value});
    const response=await fetch('/weather-settings',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
    const text=await response.text();if(!response.ok)throw new Error(text);
    weatherKey.value='';weatherFormDirty=false;$('#weatherMsg').textContent=text;refreshStatus();
  }catch(e){$('#weatherMsg').textContent=e.message||'保存失败'}finally{button.disabled=false}
});

function minuteToTime(value){const minute=Number(value)||0;return String(Math.floor(minute/60)).padStart(2,'0')+':'+String(minute%60).padStart(2,'0')}

function bindTfMediaUpload(kind){
  document.getElementById(kind+'UploadForm').addEventListener('submit',async event=>{
  event.preventDefault();
  const button=event.currentTarget.querySelector('button');
  const status=document.getElementById(kind+'UploadMsg');
  const files=Array.from(document.getElementById(kind+'UploadFiles').files);
  button.disabled=true;
  const results=[];
  try{
    for(const file of files){
      status.textContent='正在上传 '+file.name+'…';
      const data=new FormData();
      data.append(kind,file,file.name);
      try{
        const response=await fetch('/'+kind+'-upload',{method:'POST',body:data});
        const message=await response.text();
        results.push(response.ok?'已保存 '+message:file.name+'：'+message);
      }catch{results.push(file.name+'：连接中断')}
    }
    status.textContent=results.join(' · ');
  }finally{button.disabled=false}
  });
}
bindTfMediaUpload('music');
bindTfMediaUpload('video');
document.getElementById('wallpaperForm').addEventListener('submit',async event=>{
  event.preventDefault();
  const file=document.getElementById('wallpaperFile').files[0];
  if(!file)return;
  const button=event.currentTarget.querySelector('button');
  const status=document.getElementById('wallpaperMsg');
  const query=new URLSearchParams({scene:document.getElementById('wallpaperScene').value,rotated:document.getElementById('wallpaperRotated').checked?'1':'0'});
  const data=new FormData();
  data.append('wallpaper',file,file.name);
  button.disabled=true;
  status.textContent='正在上传到 TF 卡…';
  try{
    const reply=await fetch('/wallpaper-upload?'+query,{method:'POST',body:data});
    const message=await reply.text();
    status.textContent=reply.ok?'已保存到 '+message:message;
  }catch{status.textContent='连接中断，请重试'}
  finally{button.disabled=false}
});
function syncSettingState(){idleMinutes.disabled=!idleEnabled.checked;weatherLocationState.textContent=weatherAutoLocation.checked?'自动定位已启用；手动坐标将作为后备。':'自动定位已关闭；将使用手动经纬度。'}
idleEnabled.addEventListener('change',syncSettingState);weatherAutoLocation.addEventListener('change',syncSettingState);

let statusRequestPending=false;
async function refreshStatus(){
  if(document.hidden||statusRequestPending)return;
  statusRequestPending=true;
  const controller=new AbortController();
  const timeout=setTimeout(()=>controller.abort(),8000);
  try{
    const status=await(await fetch('/status',{cache:'no-store',signal:controller.signal})).json();
    $('#state').textContent=status.connected?status.ssid+' · '+status.ip:(status.portal?status.ap_ssid:'Wi-Fi 未连接');
    $('#hotspotState').textContent=status.portal?status.ap_ssid+' · http://'+status.ap_ip+' · '+(status.ap_clients??0)+' 台已连接':
      (status.ap_enabled?'热点未能启动':'热点已关闭');
    if(!networkFormDirty){
      $('#wifiEnabled').checked=status.wifi_enabled===true;
      $('#hotspotEnabled').checked=status.ap_enabled===true;
      $('#saveNetwork').disabled=false;
    }
    if(!$('#ssid').value)$('#ssid').value=status.ssid||'';
    if(document.activeElement!==fontSelect)fontSelect.value=String(status.font??0);
    if(document.activeElement!==idleMinutes)idleMinutes.value=String(status.idle_minutes??15);
    if(document.activeElement!==idleEnabled)idleEnabled.checked=status.idle_enabled!==false;
    if(document.activeElement!==sleepShowTime)sleepShowTime.checked=status.sleep_show_time===true;
    if(document.activeElement!==nightStart)nightStart.value=minuteToTime(status.night_start??0);
    if(document.activeElement!==nightEnd)nightEnd.value=minuteToTime(status.night_end??480);
    if(document.activeElement!==albumAuto)albumAuto.checked=!!status.album_auto;
    if(document.activeElement!==albumMinutes)albumMinutes.value=String(status.album_minutes??30);
    if(document.activeElement!==albumLimit)albumLimit.value=String(status.album_limit??20);
    albumLimit.max=String(status.album_capacity??20);albumState.textContent='当前 '+(status.image_count??0)+' 张；当前上限 '+(status.album_limit??20)+' 张，设备最高 '+(status.album_capacity??20)+' 张。';
    if(photoAlbum.open&&!albumLoading&&status.album_revision!==undefined&&status.album_revision!==albumRevision)refreshAlbum();
    if(document.activeElement!==weatherAuto)weatherAuto.checked=!!status.weather_auto;
    if(document.activeElement!==weatherFollow)weatherFollow.checked=status.weather_follow!==false;
    if(document.activeElement!==weatherMinutes)weatherMinutes.value=String(status.weather_minutes??30);
    if(!weatherFormDirty){
      weatherHost.value=status.weather_host||'';
      weatherKey.placeholder=status.weather_key_set?'已保存，同一 Host 可留空':'输入 API Key';
      weatherAutoLocation.checked=status.weather_auto_location!==false;
      const parts=(status.weather_location||'').split(',');
      weatherLongitude.value=parts.length===2?parts[0]:'';
      weatherLatitude.value=parts.length===2?parts[1]:'';
      const source=status.weather_location_source;
      if(source==='ip')weatherLocationState.textContent='公网 IP 定位（估算）'+(status.weather_city?'：'+status.weather_city:' · 正在查询城市');
      else if(source==='manual')weatherLocationState.textContent='手动坐标'+(status.weather_city?'：'+status.weather_city:status.weather_location?' · 正在查询城市':'');
      else if(source==='pending')weatherLocationState.textContent='正在获取公网 IP 所在城市…';
      else if(source==='unavailable')weatherLocationState.textContent='公网 IP 定位失败，设备将自动重试，也可填写手动坐标。';
      else if(status.weather_city)weatherLocationState.textContent='当前定位：'+status.weather_city;
      else syncSettingState();
    }
  }catch(e){$('#state').textContent='设备暂时无响应'}
  finally{clearTimeout(timeout);statusRequestPending=false}
}
async function personalRequest(path,params){
  const reply=await fetch(path,params?{method:'POST',body:params}:{cache:'no-store'});
  if(!reply.ok){
    const error=Error((await reply.text()).trim()||'设备请求失败');
    error.status=reply.status;throw error;
  }
  return reply.json();
}

const scanWifiButton=$('#scanNearbyWifi'), nearbyWifiSelect=$('#nearbyWifi'), scanWifiMsg=$('#wifiScanMsg');
nearbyWifiSelect.addEventListener('change',()=>{if(nearbyWifiSelect.value)$('#ssid').value=nearbyWifiSelect.value});
scanWifiButton.addEventListener('click',async()=>{
  scanWifiButton.disabled=true;
  const controller=new AbortController();
  const timeout=setTimeout(()=>controller.abort(),12000);
  scanWifiMsg.textContent='正在扫描 2.4 GHz 网络…';
  try{
    let reply=await fetch('/wifi-scan',{method:'POST',cache:'no-store',signal:controller.signal});
    if(!reply.ok)throw Error(await reply.text());
    let data=await reply.json();
    for(let i=0;data.busy&&i<12;++i){
      await new Promise(resolve=>setTimeout(resolve,750));
      reply=await fetch('/wifi-scan',{cache:'no-store',signal:controller.signal});
      if(!reply.ok)throw Error('无法读取扫描结果');
      data=await reply.json();
    }
    if(data.busy||data.failed)throw Error('扫描未完成，请重试');
    nearbyWifiSelect.replaceChildren(new Option('请选择网络',''));
    for(const network of data.networks){
      const label=network.ssid+' · '+network.rssi+' dBm'+(network.secured?' · 加密':'');
      nearbyWifiSelect.append(new Option(label,network.ssid));
    }
    nearbyWifiSelect.disabled=!data.networks.length;
    scanWifiMsg.textContent=data.networks.length?'已发现 '+data.networks.length+' 个网络':'未发现网络，可手动输入名称';
  }catch(error){scanWifiMsg.textContent=error.name==='AbortError'?'扫描请求超时，请重试':error.message}
  finally{clearTimeout(timeout);scanWifiButton.disabled=false}
});

const birthdayForm=$('#birthdayForm'), birthdayMsg=$('#birthdayMessageBox');
let selectedBirthday=null, selectedBirthdayRevision=null;
const birthdayKinds=['事件','阳历生日','农历生日','农历闰月生日'];
function updateBirthdayKind(){
  const kind=Number($('#birthdayKind').value);
  $('#birthdayYearRow').hidden=kind!==0;
  $('#birthdayYear').disabled=kind!==0;
  $('#birthdayDay').max=kind>1?'30':'31';
}
function clearBirthdayForm(){
  const today=new Date();
  birthdayForm.reset();
  $('#birthdayYear').value=today.getFullYear();
  $('#birthdayMonth').value=today.getMonth()+1;
  $('#birthdayDay').value=today.getDate();
  $('#birthdaySubmit').textContent='添加记录';
  selectedBirthday=selectedBirthdayRevision=null;
  updateBirthdayKind();
}
function showBirthdayRecords(data){
  $('#birthdayChime').checked=data.chime;
  $('#birthdayReminderTime').value=minuteToTime(data.reminderMinute??540);
  const list=$('#birthdayList');
  list.replaceChildren();
  for(const [index,record] of data.records.entries()){
    const row=document.createElement('div');
    row.className='personal-record';
    const title=document.createElement('span');
    title.textContent=[record.year||null,record.month,record.day].filter(Boolean).join('/')+' · '+birthdayKinds[record.kind]+' · '+record.title;
    const edit=document.createElement('button');
    edit.textContent='编辑';edit.type='button';edit.className='ghost';
    edit.onclick=()=>{
      selectedBirthday=index;
      selectedBirthdayRevision=data.revision;
      for(const field of ['kind','year','month','day','title','message']){
        birthdayForm.elements[field].value=record[field]||'';
      }
      if(record.kind===0)birthdayForm.elements.kind.value='0';
      updateBirthdayKind();
      $('#birthdaySubmit').textContent='保存修改';
      $('#birthdayTitle').focus();
    };
    const remove=document.createElement('button');
    remove.textContent='删除';remove.type='button';remove.className='ghost';
    remove.onclick=async()=>{
      if(!confirm('删除「'+record.title+'」？'))return;
      try{
        showBirthdayRecords(await personalRequest('/birthday-records',new URLSearchParams({operation:'delete',index,revision:data.revision})));
        clearBirthdayForm();
        birthdayMsg.textContent='记录已删除';
      }catch(error){
        if(error.status===409)personalRequest('/birthday-records').then(showBirthdayRecords).catch(()=>{});
        birthdayMsg.textContent=error.message;
      }
    };
    row.append(title,edit,remove);list.append(row);
  }
}
$('#birthdayKind').onchange=updateBirthdayKind;
$('#birthdayReset').onclick=clearBirthdayForm;
async function saveBirthdayReminder(){
  const chime=$('#birthdayChime'), time=$('#birthdayReminderTime');
  if(!time.value)return;
  chime.disabled=time.disabled=true;
  try{
    showBirthdayRecords(await personalRequest('/birthday-records',new URLSearchParams({
      operation:'sound',enabled:chime.checked?'1':'0',time:time.value
    })));
    birthdayMsg.textContent='生日提醒已保存';
  }catch(error){
    birthdayMsg.textContent=error.message;
    personalRequest('/birthday-records').then(showBirthdayRecords).catch(()=>{});
  }finally{chime.disabled=time.disabled=false}
}
$('#birthdayChime').onchange=saveBirthdayReminder;
$('#birthdayReminderTime').onchange=saveBirthdayReminder;
birthdayForm.onsubmit=async event=>{
  event.preventDefault();
  const params=new URLSearchParams(new FormData(birthdayForm));
  const encoding=new TextEncoder();
  if(encoding.encode(params.get('title').trim()).length>54||encoding.encode(params.get('message')).length>120){
    birthdayMsg.textContent='标题或备注过长，请缩短后保存';return;
  }
  params.set('operation','save');
  if(selectedBirthday!==null){
    params.set('index',selectedBirthday);
    params.set('revision',selectedBirthdayRevision);
  }
  $('#birthdaySubmit').disabled=true;
  try{
    showBirthdayRecords(await personalRequest('/birthday-records',params));
    clearBirthdayForm();birthdayMsg.textContent='记录已保存';
  }catch(error){
    if(error.status===409)personalRequest('/birthday-records').then(showBirthdayRecords).catch(()=>{});
    birthdayMsg.textContent=error.message;
  }finally{$('#birthdaySubmit').disabled=false}
};
clearBirthdayForm();
personalRequest('/birthday-records').then(showBirthdayRecords).catch(error=>birthdayMsg.textContent=error.message);

const quoteForm=$('#quoteForm'), quoteState=$('#quoteState');
let quotePoll=0;
function showQuoteSettings(data,fill=false){
  if(fill){
    quoteForm.elements.url.value=data.url;
    quoteForm.elements.field.value=data.field;
    quoteForm.elements.authorField.value=data.authorField;
    quoteForm.elements.token.value='';
    quoteForm.elements.clearToken.checked=false;
    quoteForm.elements.token.placeholder=data.hasToken?'已保存，留空保留':'选填';
  }
  $('#quotePreview').textContent=data.text+(data.author?'\n'+data.author:'');
  quoteState.textContent=data.busy?'正在获取语录…':data.status===200?'已更新语录':
    data.status===-110?'回复中未找到正文，请检查 JSON 字段':
    data.status===-112?'回复无法读取或超过 4 KB':
    data.status?'获取失败（'+data.status+'）':data.url?'等待联网更新':'正在使用本地语录';
  clearTimeout(quotePoll);
  if(data.busy)quotePoll=setTimeout(async()=>{
    try{showQuoteSettings(await personalRequest('/quote-settings'))}
    catch(error){quoteState.textContent=error.message}
  },800);
}
quoteForm.onsubmit=async event=>{
  event.preventDefault();
  try{showQuoteSettings(await personalRequest('/quote-settings',new URLSearchParams(new FormData(quoteForm))),true)}
  catch(error){quoteState.textContent=error.message}
};
$('#quoteRefresh').onclick=async()=>{
  try{showQuoteSettings(await personalRequest('/quote-refresh',new URLSearchParams()))}
  catch(error){quoteState.textContent=error.message}
};
personalRequest('/quote-settings').then(data=>showQuoteSettings(data,true)).catch(error=>quoteState.textContent=error.message);
const xiaozhiForm=$('#xiaozhiForm'), xiaozhiMsg=$('#xiaozhiMsg');
function showXiaozhiSettings(data){
  xiaozhiForm.elements.url.value=data.url;
  xiaozhiForm.elements.version.value=String(data.version);
  xiaozhiForm.elements.token.value='';
  xiaozhiForm.elements.clearToken.checked=false;
  xiaozhiForm.elements.token.placeholder=data.hasToken?'已保存，留空保留':'选填';
}
personalRequest('/xiaozhi-settings').then(showXiaozhiSettings).catch(error=>xiaozhiMsg.textContent=error.message);
xiaozhiForm.onsubmit=async event=>{
  event.preventDefault();
  try{
    showXiaozhiSettings(await personalRequest('/xiaozhi-settings',new URLSearchParams(new FormData(xiaozhiForm))));
    xiaozhiMsg.textContent='小智设置已保存';
  }catch(error){xiaozhiMsg.textContent=error.message}
};
const desktopForm=$('#desktopForm'), desktopMsg=$('#desktopMsg');
const standbyBrightness=$('#standbyBrightness');
function showStandbyBrightness(){ $('#standbyBrightnessValue').value=standbyBrightness.value+'%'; }
standbyBrightness.addEventListener('input',showStandbyBrightness);
function showDesktopSettings(data,fill=false){
  const charge=data.percent<0?'':(' · '+data.percent+'%');
  const volts=data.millivolts>0?(' · '+data.millivolts+' mV'):'';
  $('#desktopBattery').textContent=data.status+charge+volts;
  if(fill){
    desktopForm.elements.standby.value=String(data.standby);
    desktopForm.elements.theme.value=String(data.theme);
    desktopForm.elements.sleepAfter.value=data.sleepAfter;
    standbyBrightness.value=data.brightness??25;
    showStandbyBrightness();
    $('#desktopSaver').checked=data.saver;
  }
}
personalRequest('/desktop-settings').then(data=>showDesktopSettings(data,true))
  .catch(error=>desktopMsg.textContent=error.message);
desktopForm.onsubmit=async event=>{
  event.preventDefault();
  const params=new URLSearchParams(new FormData(desktopForm));
  params.set('saver',$('#desktopSaver').checked?'1':'0');
  try{
    showDesktopSettings(await personalRequest('/desktop-settings',params),true);
    desktopMsg.textContent='待机和电池设置已保存';
  }catch(error){desktopMsg.textContent=error.message}
};
setInterval(()=>{
  if(!document.hidden&&$('#desktopPanel').open) personalRequest('/desktop-settings').then(showDesktopSettings).catch(()=>{});
},5000);
document.addEventListener('visibilitychange',()=>{if(!document.hidden)refreshStatus()});
syncSettingState();refreshStatus();setInterval(refreshStatus,5000);render();
</script>
</body>
</html>
)HTML";
