#include "app.h"
#include <json-c/json.h>
#include <ifaddrs.h>
#include <limits.h>
#include <net/if.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <poll.h>
#include <pthread.h>

#define WEB_BODY_MAX 32768
#define WEB_HISTORY_MAX 120
#define WEB_DEFAULT_PORT 8765

typedef enum {
  JOB_NONE, JOB_CHAT, JOB_CONFIG, JOB_KEY, JOB_VAULT, JOB_LOCK, JOB_CLEAR, JOB_WORKSPACE
} JobType;
typedef struct {
  JobType type;
  char text[8192];
  char arg[1024];
  char arg2[1024];
  bool flag;
} WebJob;

typedef struct {
  int fd;
  char method[8];
  char path[128];
  char host[128];
  char origin[256];
  char token[96];
  char body[WEB_BODY_MAX + 1];
  size_t body_len;
  bool loopback_client;
  bool local_lan_client;
} Request;

static pthread_mutex_t web_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t web_cond = PTHREAD_COND_INITIALIZER;
static WebJob web_job;
static bool web_busy, approval_waiting, approval_answered, approval_allow;
static volatile sig_atomic_t web_stopping;
static char approval_text[65536], web_token[65], *web_state;
static char command_output[16385];
#define WEB_LISTENERS_MAX 16
static int web_listeners[WEB_LISTENERS_MAX];
static size_t web_listener_count;
static char web_hosts[WEB_LISTENERS_MAX][64];
static int web_port = WEB_DEFAULT_PORT;
static bool web_proxy_mode;
static App *web_app;
volatile sig_atomic_t web_cancel;
bool web_mode;

static const char *const page[] = {
"<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>Nix-AI</title><style>",
"*{box-sizing:border-box}body{margin:0;background:#0f171b;color:#e5ede5;font:15px/1.55 system-ui,-apple-system,Segoe UI,sans-serif}button,input,select,textarea{font:inherit}button{cursor:pointer;border:1px solid #3f5b58;background:#1f3032;color:#e5ede5;border-radius:8px;padding:9px 13px}button:hover{border-color:#8ef0ba;color:#8ef0ba}.shell{max-width:1050px;margin:auto;min-height:100vh;display:flex;flex-direction:column;padding:0 18px}.top{height:66px;display:flex;align-items:center;gap:12px;border-bottom:1px solid #263a3c;position:sticky;top:0;background:#0f171b;z-index:2}.badge{background:#8cedb9;color:#10241f;font-weight:900;border-radius:6px;padding:4px 8px}.brand{font-weight:750;font-size:18px}.muted{color:#96b0a9}.spacer{flex:1}.status{font-size:12px;color:#8ef0ba}.messages{flex:1;padding:28px 0 18px}.empty{text-align:center;color:#96b0a9;margin:17vh auto 0;max-width:520px}.empty h1{font-size:34px;color:#e5ede5;margin:8px}.bubble{max-width:850px;margin:16px auto;padding:15px 18px;border-radius:12px;white-space:pre-wrap;overflow-wrap:anywhere}.user{background:#1c3232;border:1px solid #31504c}.assistant{background:#151f23;border:1px solid #263a3c}.role{font-size:11px;color:#8ef0ba;font-weight:700;letter-spacing:.09em;text-transform:uppercase;margin-bottom:6px}.live{opacity:.9;border-style:dashed}.composer{position:sticky;bottom:0;background:linear-gradient(transparent,#0f171b 25%);padding:14px 0 18px}.composebox{max-width:850px;margin:auto;border:1px solid #3f5b58;background:#151f23;border-radius:13px;padding:8px;display:flex;gap:8px;align-items:flex-end}.composebox textarea{resize:vertical;min-height:46px;max-height:200px;flex:1;background:transparent;border:0;color:inherit;outline:none;padding:10px}.primary{background:#8cedb9;color:#10241f;border-color:#8cedb9;font-weight:750}.toolbar{max-width:850px;margin:7px auto 0;display:flex;gap:8px;align-items:center}.tiny{font-size:12px}.panel{display:none;position:fixed;inset:0;background:#0009;z-index:5;align-items:center;justify-content:center;padding:15px}.panel.open{display:flex}.card{width:min(620px,100%);max-height:90vh;overflow:auto;background:#152125;border:1px solid #3f5b58;border-radius:14px;padding:22px;box-shadow:0 20px 80px #0008}.card h2{margin:0 0 12px}.field{display:grid;gap:5px;margin:13px 0}.field input,.field select{width:100%;background:#0f171b;border:1px solid #3f5b58;border-radius:7px;padd",
"ing:10px;color:#e5ede5}.actions{display:flex;justify-content:flex-end;gap:8px;margin-top:18px}.proposal{background:#0e171a;border:1px solid #3f5b58;padding:14px;border-radius:8px;max-height:48vh;overflow:auto;white-space:pre-wrap;overflow-wrap:anywhere;font:13px/1.5 ui-monospace,monospace}.danger{color:#f4c274}.foot{max-width:850px;margin:0 auto;color:#96b0a9;font-size:11px;padding:0 2px 4px}@media(max-width:600px){.shell{padding:0 10px}.brand{font-size:16px}.bubble{padding:12px}.toolbar{flex-wrap:wrap}}</style></head><body><div class=\"shell\"><header class=\"top\"><span class=\"badge\">N</span><span class=\"brand\">Nix-AI</span><span class=\"muted tiny\" id=\"workspace\"></span><span class=\"spacer\"></span><span class=\"status\" id=\"status\">connecting…</span><button onclick=\"settings(true)\">Settings</button></header><main class=\"messages\" id=\"messages\"><div class=\"empty\"><span class=\"badge\">N</span><h1>Private by default.</h1><p>Chat with your local model or hosted provider. Review and approve every local action.</p></div></main><section class=\"composer\"><div class=\"composebox\"><textarea id=\"input\" placeholder=\"Message Nix-AI…\" rows=\"1\"></textarea><button id=\"send\" class=\"primary\" onclick=\"send()\">Send</button></div><div class=\"toolbar\"><button class=\"tiny\" onclick=\"sendCommand('/map')\">Map workspace</button><button class=\"tiny\" onclick=\"sendCommand('/clear')\">Clear chat</button><button class=\"tiny\" id=\"cancel\" onclick=\"post('/api/cancel',{})\" style=\"display:none\">Cancel</button><span class=\"spacer\"></span><span class=\"tiny muted\" id=\"model\"></span></div><div class=\"foot\">Local action execution is not sandboxed. Approve only proposals you understand. Web control is bound to this computer only.</div><details id=\"cmdpanel\" style=\"max-width:850px;margin:10px auto;color:#96b0a9\"><summary>Last local command output · not sent to model</summary><pre id=\"command-output\" class=\"proposal\"></pre></details></section></div><div class=\"panel\" id=\"approval\"><div class=\"card\"><h2>Permission review</h2><p class=\"muted\">Exact proposal · nothing executes until you approve.</p><div class=\"proposal\" id=\"proposal\"></div><div class=\"actions\"><button onclick=\"decide(false)\">Deny</button><button class=\"primary\" onclick=\"decide(true)\">Approve once</button></div></div></div><div class=\"panel\" id=\"settings\"><div class=\"card\"><h2>Settings</h2><div class=\"field\"><label>Provider</label><select id=\"provider\" onchange=\"loadModels(this.value)\"><option value=\"ollama\">Local Ollama</option><option value=\"openai\">OpenAI</option><option",
" value=\"anthropic\">Anthropic</option><option value=\"deepseek\">DeepSeek</option><option value=\"oneprovider\">OneProvider</option></select></div><div class=\"field\"><label>Model</label><select id=\"modelid\"><option>Loading models…</option></select><span class=\"muted tiny\" id=\"modelhint\">Choose an installed model or a model available to your provider.</span></div><div class=\"field\"><label>Workspace folder</label><input id=\"workspacepath\" placeholder=\"/path/to/project\"></div><button onclick=\"saveWorkspace()\">Use workspace folder</button><button onclick=\"saveConfig()\">Use this model</button><hr style=\"border-color:#263a3c;margin:20px 0\"><h3>Vault & API key</h3><div class=\"field\"><label>Vault passphrase</label><input id=\"pass\" type=\"password\" autocomplete=\"new-password\" placeholder=\"Passphrase\"></div><div class=\"field\"><label>Confirm passphrase (for new vault)</label><input id=\"confirm\" type=\"password\" autocomplete=\"new-password\" placeholder=\"Only needed when creating\"></div><div style=\"display:flex;gap:8px;flex-wrap:wrap\"><button onclick=\"vault(false)\">Unlock vault</button><button onclick=\"vault(true)\">Create vault</button><button onclick=\"post('/api/lock',{})\">Lock vault</button></div><div class=\"field\"><label>Provider API key</label><input id=\"key\" type=\"password\" autocomplete=\"off\" placeholder=\"Key (cleared after save)\"></div><label class=\"tiny\"><input type=\"checkbox\" id=\"savekey\" checked> Save encrypted in unlocked vault</label><div style=\"display:flex;gap:8px;margin-top:10px\"><select id=\"keyprovider\"><option>openai</option><option>anthropic</option><option>deepseek</option><option>oneprovider</option></select><button onclick=\"saveKey()\">Set key</button></div><p class=\"muted tiny\" id=\"vaultstatus\"></p><div class=\"actions\"><button onclick=\"settings(false)\">Close</button></div></div></div><div class=\"panel open\" id=\"login\"><div class=\"card\"><h2>Unlock Nix-AI web UI</h2><p class=\"muted\">Enter the one-run access code printed in the Nix-AI terminal.</p><div class=\"field\"><label>Access code</label><input id=\"access-code\" type=\"password\" autocomplete=\"current-password\" placeholder=\"48-character code\"></div><div class=\"actions\"><button class=\"primary\" onclick=\"login()\">Connect</button></div></div></div><script>"
};
static const char *const page_js[] = {
"let token=sessionStorage.getItem('nixToken')||'',busy=false,last='';async function login(){let code=document.getElementById('access-code').value.trim();let r=await fetch('/api/auth',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({code})});if(!r.ok){document.getElementById('access-code').value='';return alert('Invalid access code')}token=code;sessionStorage.setItem('nixToken',token);document.getElementById('access-code').value='';document.getElementById('login').classList.remove('open');poll()}async function post(url,obj){let r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json','X-Nix-AI-Token':token},body:JSON.stringify(obj)});let d=await r.json().catch(()=>({error:'Request failed'}));if(!r.ok)alert(d.error||'Request failed');return d}async function send(){let e=document.getElementById('input'),t=e.value.trim();if(!t||busy)return;let r=await post('/api/chat',{text:t});if(!r.error){e.value='';busy=true;draw();}}function sendCommand(t){document.getElementById('input').value=t;send()}function settings(v){document.getElementById('settings').classList.toggle('open',v);if(v)loadModels(document.getElementById('provider').value,document.getElementById('modelid').value)}async function loadModels(provider,selected=''){let el=document.getElementById('modelid'),hint=document.getElementById('modelhint');el.innerHTML='<option>Loading models…</option>';el.disabled=true;try{let d=await post('/api/models',{provider});el.innerHTML='';for(let m of d.models||[]){let o=document.createElement('option');o.value=m;o.textContent=m;el.appendChild(o)}if(selected&&!Array.from(el.options).some(o=>o.value===selected)){let o=document.createElement('option');o.value=selected;o.textContent=selected+' · current';el.appendChild(o)}if(!el.options.length){let o=document.createElement('option');o.value='';o.textContent='No models found';el.appendChild(o)}el.disabled=false;if(selected)el.value=selected;hint.textContent=d.note||((d.models||[]).length?'Select a model.':'Add a provider key or install a local model, then refresh Settings.')}catch(e){el.innerHTML='<option value="">Could not load models</option>';el.disabled=false;hint.textContent='Check the provider connection, API key, or installed local models.'}}", 
"async function saveWorkspace(){let p=document.getElementById('workspacepath').value.trim();if(!p)return alert('Enter a workspace folder');let r=await post('/api/workspace',{path:p});if(!r.error)settings(false)}async function saveConfig(){let p=document.getElementById('provider').value,m=document.getElementById('modelid').value.trim();if(!m)return alert('Enter a model ID or local tag');let r=await post('/api/config',{provider:p,model:m});if(!r.error)settings(false)}async function vault(create){let p=document.getElementById('pass').value,c=document.getElementById('confirm').value;if(!p)return alert('Enter the passphrase');let r=await post('/api/vault',{passphrase:p,confirm:c,create});document.getElementById('pass').value='';document.getElementById('confirm').value='';document.getElementById('vaultstatus').textContent=r.message||r.error||''}async function saveKey(){let key=document.getElementById('key').value;if(!key)return alert('Enter a key');let r=await post('/api/key',{provider:document.getElementById('keyprovider').value,key,save:document.getElementById('savekey').checked});document.getElementById('key').value='';document.getElementById('vaultstatus').textContent=r.message||r.error||''}async function decide(allow){await post('/api/approval',{allow})}function esc(s){return s}function draw(s){if(!s)return;busy=s.busy;document.getElementById('status').textContent=s.busy?(s.generating?'thinking…':'working…'):(s.notice|| (s.connected?'online':'ready'));document.getElementById('model').textContent=(s.provider||'ollama')+' · '+(s.model||'');document.getElementById('workspace').textContent=s.workspace||'';document.getElementById('cancel').style.display=s.busy?'':'none';document.getElementById('send').disabled=busy;let root=document.getElementById('messages');if(s.messages.length===0&&!s.partial){root.innerHTML='<div class=\"empty\"><span class=\"badge\">N</span><h1>Private by default.</h1><p>Chat with your local model or hosted provider.",
" Review and approve every local action.</p></div>'}else{let html=s.messages.map(m=>'<article class=\"bubble '+(m.role==='user'?'user':'assistant')+'\"><div class=\"role\">'+(m.role==='user'?'You':'Nix-AI')+'</div><div></div></article>').join('');root.innerHTML=html;let nodes=root.querySelectorAll('.bubble>div+div');s.messages.forEach((m,i)=>nodes[i].textContent=m.content);if(s.generating&&s.partial){let a=document.createElement('article');a.className='bubble assistant live';a.innerHTML='<div class=\"role\">Nix-AI · generating</div><div></div>';a.lastChild.textContent=s.partial;root.appendChild(a)}root.scrollTop=root.scrollHeight}let ap=document.getElementById('approval');if(s.approval){document.getElementById('proposal').textContent=s.approval;ap.classList.add('open')}else ap.classList.remove('open');if(!document.getElementById('settings').classList.contains('open')){document.getElementById('provider').value=s.provider||'ollama';if(Array.from(document.getElementById('modelid').options).some(o=>o.value===(s.model||'')))document.getElementById('modelid').value=s.model||''}document.getElementById('workspacepath').value=s.workspace||'';document.getElementById('vaultstatus').textContent=s.notice|| (s.vault?'Vault unlocked':'Vault locked or not opened');document.getElementById('command-output').textContent=s.command_output||'';document.getElementById('cmdpanel').open=!!s.command_output;if(s.notice)document.getElementById('status').title=s.notice}async function poll(){try{let r=await fetch('/api/state',{headers:{'X-Nix-AI-Token':token},cache:'no-store'});if(r.ok)draw(await r.json());else if(r.status===403){token='';sessionStorage.removeItem('nixToken');document.getElementById('login').classList.add('open')}}catch(e){}if(token)setTimeout(poll,650)}document.getElementById('input').addEventListener('keydown',e=>{if(e.key==='Enter'&&!e.shiftKey){e.preventDefault();send()}});document.getElementById('access-code').addEventListener('keydown',e=>{if(e.key==='Enter')login()});if(token)poll();else document.getElementById('login').classList.add('open');"
};

static void send_all(int fd, const char *p, size_t n) {
  while (n) {
    ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
    if (w < 0 && errno == EINTR)
      continue;
    if (w <= 0)
      break;
    p += w;
    n -= (size_t)w;
  }
}
static void reply(int fd, int status, const char *type, const char *body, size_t n) {
  char header[512];
  const char *reason = status == 200 ? "OK" : status == 202 ? "Accepted" :
                       status == 400 ? "Bad Request" : status == 403 ? "Forbidden" :
                       status == 404 ? "Not Found" : status == 409 ? "Conflict" :
                       status == 413 ? "Payload Too Large" : "Internal Server Error";
  int k = snprintf(header, sizeof header,
                   "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                   "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                   "Content-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; "
                   "script-src 'self' 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'\r\n"
                   "Connection: close\r\n\r\n", status, reason, type, n);
  if (k > 0)
    send_all(fd, header, (size_t)k);
  send_all(fd, body, n);
}
static void json_reply(int fd, int status, json_object *obj) {
  const char *s = json_object_to_json_string_ext(obj, JSON_C_TO_STRING_PLAIN);
  reply(fd, status, "application/json; charset=utf-8", s, strlen(s));
}
static void error_reply(int fd, int status, const char *message) {
  json_object *o = json_object_new_object();
  json_object_object_add(o, "error", json_object_new_string(message));
  json_reply(fd, status, o);
  json_object_put(o);
}
static bool copy_header(char *dst, size_t cap, const char *headers, const char *name) {
  const char *p = strcasestr(headers, name);
  if (!p)
    return false;
  p += strlen(name);
  while (*p == ' ' || *p == '\t')
    p++;
  size_t n = strcspn(p, "\r\n");
  while (n && (p[n - 1] == ' ' || p[n - 1] == '\t'))
    n--;
  if (n >= cap)
    return false;
  memcpy(dst, p, n);
  dst[n] = 0;
  return true;
}
static bool receive_request(int fd, Request *r) {
  char raw[WEB_BODY_MAX + 8192];
  size_t used = 0, head = 0, expected = 0;
  while (used < sizeof raw - 1) {
    ssize_t n = recv(fd, raw + used, sizeof raw - 1 - used, 0);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      return false;
    used += (size_t)n;
    raw[used] = 0;
    char *end = strstr(raw, "\r\n\r\n");
    if (end && !head) {
      head = (size_t)(end - raw) + 4;
      if (sscanf(raw, "%7s %127s", r->method, r->path) != 2)
        return false;
      copy_header(r->host, sizeof r->host, raw, "Host:");
      copy_header(r->origin, sizeof r->origin, raw, "Origin:");
      copy_header(r->token, sizeof r->token, raw, "X-Nix-AI-Token:");
      char *cl = strcasestr(raw, "Content-Length:");
      if (cl) {
        long value = strtol(cl + 15, NULL, 10);
        if (value < 0 || value > WEB_BODY_MAX)
          return false;
        expected = (size_t)value;
      }
    }
    if (head && used >= head + expected) {
      r->body_len = expected;
      if (expected)
        memcpy(r->body, raw + head, expected);
      r->body[expected] = 0;
      return true;
    }
  }
  return false;
}
static json_object *parse_body(Request *r) {
  if (!r->body_len)
    return json_object_new_object();
  return json_tokener_parse(r->body);
}
static const char *json_string(json_object *o, const char *key) {
  json_object *v = NULL;
  return json_object_object_get_ex(o, key, &v) && json_object_is_type(v, json_type_string)
             ? json_object_get_string(v)
             : "";
}
static void wipe_json_string(json_object *o, const char *key) {
  json_object *v = NULL;
  if (json_object_object_get_ex(o, key, &v) && json_object_is_type(v, json_type_string)) {
    char *s = (char *)json_object_get_string(v);
    secure_wipe(s, strlen(s));
  }
}
static bool queue_job(int fd, const WebJob *job) {
  pthread_mutex_lock(&web_mutex);
  if (web_busy || web_stopping) {
    pthread_mutex_unlock(&web_mutex);
    error_reply(fd, 409, "Another request is being processed");
    return false;
  }
  web_busy = true;
  web_job = *job;
  pthread_cond_signal(&web_cond);
  pthread_mutex_unlock(&web_mutex);
  json_object *o = json_object_new_object();
  json_object_object_add(o, "accepted", json_object_new_boolean(true));
  json_reply(fd, 202, o);
  json_object_put(o);
  return true;
}
static bool proxy_host_syntax(const char *host) {
  size_t n = strlen(host);
  if (!n || n >= 128)
    return false;
  for (size_t i = 0; i < n; i++) {
    unsigned char c = (unsigned char)host[i];
    if (!isalnum(c) && !strchr(".-:[]", c))
      return false;
  }
  return true;
}
static bool valid_host(Request *r) {
  for (size_t i = 0; i < web_listener_count; i++)
    if (!strcmp(r->host, web_hosts[i]))
      return true;
  char loopback[64], localhost[64];
  snprintf(loopback, sizeof loopback, "127.0.0.1:%d", web_port);
  snprintf(localhost, sizeof localhost, "localhost:%d", web_port);
  if (!strcmp(r->host, loopback) || !strcmp(r->host, localhost))
    return true;
  return web_proxy_mode && r->local_lan_client && proxy_host_syntax(r->host);
}
static bool safe_origin(const char *origin) {
  const char *host = !strncmp(origin, "https://", 8) ? origin + 8
                     : !strncmp(origin, "http://", 7) ? origin + 7
                                                       : NULL;
  if (!host || !*host)
    return false;
  for (const unsigned char *p = (const unsigned char *)host; *p; p++)
    if (!isalnum(*p) && !strchr(".-:[]", *p))
      return false;
  return true;
}
static bool valid_origin(Request *r) {
  if (!valid_host(r))
    return false;
  if (!r->origin[0])
    return true;
  char expected[160];
  snprintf(expected, sizeof expected, "http://%s", r->host);
  if (!strcmp(r->origin, expected))
    return true;
  snprintf(expected, sizeof expected, "https://%s", r->host);
  if (!strcmp(r->origin, expected))
    return true;
  return web_proxy_mode && r->local_lan_client && safe_origin(r->origin);
}
static bool authorized(Request *r) {
  return valid_origin(r) && !strcmp(r->token, web_token);
}
static bool valid_model_id(const char *s) {
  static const char allowed[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./:-";
  size_t n = strlen(s);
  return n > 0 && n < 128 && strspn(s, allowed) == n && !strcasestr(s, "cloud");
}
static void handle_model_list(Request *r, json_object *request) {
  const char *name = json_string(request, "provider");
  int provider = !strcmp(name, "ollama") ? 0 : !strcmp(name, "openai") ? 1
               : !strcmp(name, "anthropic") ? 2 : !strcmp(name, "deepseek") ? 3
               : !strcmp(name, "oneprovider") ? 4 : -1;
  if (provider < 0) {
    error_reply(r->fd, 400, "Unknown provider");
    return;
  }
  Buffer body;
  buf_init(&body);
  int rc = provider ? cloud_catalog(provider, &body)
                    : model_catalog(web_app, &body) ? 1 : -1;
  json_object *root = rc == 1 && body.data ? json_tokener_parse(body.data) : NULL;
  json_object *list = NULL, *result = json_object_new_object(), *models = json_object_new_array();
  if (root && json_object_object_get_ex(root, provider ? "data" : "models", &list) &&
      json_object_is_type(list, json_type_array)) {
    for (size_t i = 0; i < json_object_array_length(list); i++) {
      json_object *item = json_object_array_get_idx(list, i), *id = NULL;
      if (json_object_object_get_ex(item, provider ? "id" : "name", &id) &&
          json_object_is_type(id, json_type_string)) {
        const char *value = json_object_get_string(id);
        if (valid_model_id(value))
          json_object_array_add(models, json_object_new_string(value));
      }
    }
  }
  json_object_object_add(result, "models", models);
  json_object_object_add(result, "note", json_object_new_string(
      rc == 0 ? "Add an API key or unlock the vault to load this provider's catalog."
      : rc < 0 ? provider ? "Provider catalog unavailable; check the API key and connection."
                         : "Ollama is unavailable or has no installed models."
               : ""));
  json_reply(r->fd, 200, result);
  json_object_put(result);
  if (root)
    json_object_put(root);
  buf_free(&body);
}
static void handle(Request *r) {
  if (!strcmp(r->method, "GET") && !strcmp(r->path, "/")) {
    if (!valid_host(r)) {
      error_reply(r->fd, 403, "Forbidden");
      return;
    }
    Buffer html;
    buf_init(&html);
    for (size_t i = 0; i < sizeof page / sizeof *page; i++)
      buf_append(&html, page[i]);
    for (size_t i = 0; i < sizeof page_js / sizeof *page_js; i++)
      buf_append(&html, page_js[i]);
    buf_append(&html, "</script></body></html>");
    reply(r->fd, 200, "text/html; charset=utf-8", html.data, html.len);
    buf_free(&html);
    return;
  }
  if (!strcmp(r->method, "POST") && !strcmp(r->path, "/api/auth")) {
    if (!valid_origin(r)) {
      error_reply(r->fd, 403, "Forbidden");
      return;
    }
    json_object *auth = parse_body(r);
    const char *code = auth ? json_string(auth, "code") : "";
    bool ok = strlen(code) == strlen(web_token) &&
              CRYPTO_memcmp(code, web_token, strlen(web_token)) == 0;
    if (auth)
      wipe_json_string(auth, "code");
    if (!ok) {
      if (auth)
        json_object_put(auth);
      error_reply(r->fd, 403, "Invalid access code");
      return;
    }
    json_object *result = json_object_new_object();
    json_object_object_add(result, "authenticated", json_object_new_boolean(true));
    json_reply(r->fd, 200, result);
    json_object_put(result);
    json_object_put(auth);
    return;
  }
  if (!authorized(r)) {
    error_reply(r->fd, 403, "Forbidden");
    return;
  }
  if (!strcmp(r->method, "GET") && !strcmp(r->path, "/api/state")) {
    pthread_mutex_lock(&web_mutex);
    const char *s = web_state ? web_state : "{}";
    char *copy = xstrdup(s);
    pthread_mutex_unlock(&web_mutex);
    reply(r->fd, 200, "application/json; charset=utf-8", copy, strlen(copy));
    free(copy);
    return;
  }
  if (strcmp(r->method, "POST")) {
    error_reply(r->fd, 404, "Not found");
    return;
  }
  json_object *o = parse_body(r);
  if (!o) {
    error_reply(r->fd, 400, "Invalid JSON");
    return;
  }
  if (!strcmp(r->path, "/api/models")) {
    handle_model_list(r, o);
    json_object_put(o);
    return;
  }
  WebJob job = {0};
  if (!strcmp(r->path, "/api/chat")) {
    job.type = JOB_CHAT;
    snprintf(job.text, sizeof job.text, "%s", json_string(o, "text"));
    if (!job.text[0] || strlen(job.text) >= sizeof job.text - 1)
      error_reply(r->fd, 400, "Message is empty or too long");
    else
      queue_job(r->fd, &job);
  } else if (!strcmp(r->path, "/api/config")) {
    job.type = JOB_CONFIG;
    snprintf(job.arg, sizeof job.arg, "%s", json_string(o, "provider"));
    snprintf(job.arg2, sizeof job.arg2, "%s", json_string(o, "model"));
    if (!job.arg[0] || !job.arg2[0] || strlen(json_string(o, "provider")) >= 24 ||
        strlen(json_string(o, "model")) >= 128)
      error_reply(r->fd, 400, "Provider or model is missing or too long");
    else
      queue_job(r->fd, &job);
  } else if (!strcmp(r->path, "/api/workspace")) {
    job.type = JOB_WORKSPACE;
    snprintf(job.text, sizeof job.text, "%s", json_string(o, "path"));
    if (!job.text[0] || strlen(json_string(o, "path")) >= PATH_MAX)
      error_reply(r->fd, 400, "Workspace path is missing or too long");
    else
      queue_job(r->fd, &job);
  } else if (!strcmp(r->path, "/api/key")) {
    job.type = JOB_KEY;
    snprintf(job.arg, sizeof job.arg, "%s", json_string(o, "provider"));
    snprintf(job.text, sizeof job.text, "%s", json_string(o, "key"));
    json_object *save = NULL;
    job.flag = json_object_object_get_ex(o, "save", &save) && json_object_get_boolean(save);
    if (!job.arg[0] || !job.text[0] || strlen(json_string(o, "key")) >= 1024)
      error_reply(r->fd, 400, "Provider or key is missing or too long");
    else
      queue_job(r->fd, &job);
    wipe_json_string(o, "key");
    secure_wipe(job.text, sizeof job.text);
  } else if (!strcmp(r->path, "/api/vault")) {
    job.type = JOB_VAULT;
    snprintf(job.text, sizeof job.text, "%s", json_string(o, "passphrase"));
    snprintf(job.arg, sizeof job.arg, "%s", json_string(o, "confirm"));
    json_object *create = NULL;
    job.flag = json_object_object_get_ex(o, "create", &create) && json_object_get_boolean(create);
    if (!job.text[0] || strlen(json_string(o, "passphrase")) >= 512 ||
        strlen(json_string(o, "confirm")) >= 512)
      error_reply(r->fd, 400, "Passphrase or confirmation is missing or too long");
    else
      queue_job(r->fd, &job);
    wipe_json_string(o, "passphrase");
    wipe_json_string(o, "confirm");
    secure_wipe(job.text, sizeof job.text);
    secure_wipe(job.arg, sizeof job.arg);
  } else if (!strcmp(r->path, "/api/lock")) {
    job.type = JOB_LOCK;
    queue_job(r->fd, &job);
  } else if (!strcmp(r->path, "/api/clear")) {
    job.type = JOB_CLEAR;
    queue_job(r->fd, &job);
  } else if (!strcmp(r->path, "/api/cancel")) {
    web_cancel = 1;
    json_object_object_add(o, "accepted", json_object_new_boolean(true));
    json_reply(r->fd, 202, o);
  } else if (!strcmp(r->path, "/api/approval")) {
    json_object *allow = NULL;
    pthread_mutex_lock(&web_mutex);
    if (!approval_waiting || approval_answered) {
      pthread_mutex_unlock(&web_mutex);
      error_reply(r->fd, 409, "No pending approval");
    } else if (!json_object_object_get_ex(o, "allow", &allow)) {
      pthread_mutex_unlock(&web_mutex);
      error_reply(r->fd, 400, "Decision is required");
    } else {
      approval_allow = json_object_get_boolean(allow);
      approval_answered = true;
      approval_waiting = false;
      pthread_cond_broadcast(&web_cond);
      pthread_mutex_unlock(&web_mutex);
      json_object_object_add(o, "accepted", json_object_new_boolean(true));
      json_reply(r->fd, 202, o);
    }
  } else
    error_reply(r->fd, 404, "Not found");
  json_object_put(o);
}

static void publish_state(App *app) {
  json_object *root = json_object_new_object(), *messages = json_object_new_array();
  size_t first = app->hist.len > WEB_HISTORY_MAX ? app->hist.len - WEB_HISTORY_MAX : 0;
  for (size_t i = first; i < app->hist.len; i++) {
    Message *m = &app->hist.v[i];
    if (m->hidden)
      continue;
    json_object *item = json_object_new_object();
    json_object_object_add(item, "role", json_object_new_string(m->role ? m->role : "assistant"));
    json_object_object_add(item, "content", json_object_new_string(m->content ? m->content : ""));
    json_object_array_add(messages, item);
  }
  json_object_object_add(root, "messages", messages);
  json_object_object_add(root, "partial", json_object_new_string(app->response.data ? app->response.data : ""));
  json_object_object_add(root, "notice", json_object_new_string(app->notice));
  pthread_mutex_lock(&web_mutex);
  bool busy = web_busy;
  json_object_object_add(root, "busy", json_object_new_boolean(busy));
  pthread_mutex_unlock(&web_mutex);
  json_object_object_add(root, "generating", json_object_new_boolean(app->generating));
  json_object_object_add(root, "connected", json_object_new_boolean(app->connected));
  json_object_object_add(root, "provider", json_object_new_string(provider_name(app->provider)));
  json_object_object_add(root, "model", json_object_new_string(app->ollama.model));
  json_object_object_add(root, "workspace", json_object_new_string(workspace_path()));
  json_object_object_add(root, "vault", json_object_new_boolean(cloud_web_vault_unlocked()));
  pthread_mutex_lock(&web_mutex);
  json_object_object_add(root, "command_output", json_object_new_string(command_output));
  pthread_mutex_unlock(&web_mutex);
  pthread_mutex_lock(&web_mutex);
  json_object_object_add(root, "approval", approval_waiting ? json_object_new_string(approval_text)
                                                            : json_object_new_null());
  const char *json = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PLAIN);
  char *copy = xstrdup(json ? json : "{}");
  free(web_state);
  web_state = copy;
  pthread_mutex_unlock(&web_mutex);
  json_object_put(root);
}

static bool web_approve_request(const char *proposal) {
  pthread_mutex_lock(&web_mutex);
  snprintf(approval_text, sizeof approval_text, "%s", proposal);
  approval_waiting = true;
  approval_answered = false;
  pthread_mutex_unlock(&web_mutex);
  publish_state(web_app);
  pthread_mutex_lock(&web_mutex);
  while (!approval_answered && !web_stopping)
    pthread_cond_wait(&web_cond, &web_mutex);
  bool ok = approval_answered && approval_allow;
  approval_waiting = false;
  approval_answered = false;
  approval_text[0] = 0;
  pthread_mutex_unlock(&web_mutex);
  publish_state(web_app);
  return ok;
}
bool web_approve(const char *proposal) { return web_approve_request(proposal); }
void web_publish(App *app) {
  if (web_mode && web_app == app)
    publish_state(app);
}
void web_command_log(const char *data, size_t len, bool done) {
  (void)done;
  pthread_mutex_lock(&web_mutex);
  if (len >= sizeof command_output)
    len = sizeof command_output - 1;
  if (data && len)
    memcpy(command_output, data, len);
  command_output[len] = 0;
  pthread_mutex_unlock(&web_mutex);
  if (web_app)
    publish_state(web_app);
}

static void run_chat(App *app, const char *text) {
  if (!strcmp(text, "/clear")) {
    hist_wipe(&app->hist);
    buf_clear(&app->response);
    snprintf(app->notice, sizeof app->notice, "Chat cleared");
    return;
  }
  const char *command = NULL;
  if (!strncmp(text, "/run ", 5))
    command = text + 5;
  else if (!strncmp(text, "/read ", 6)) {
    buf_clear(&app->response);
    buf_append(&app->response, "READ ");
    buf_append(&app->response, text + 6);
    agent_review(app);
  } else if (!strcmp(text, "/map") || !strncmp(text, "/map ", 5)) {
    buf_clear(&app->response);
    buf_append(&app->response, "MAP ");
    buf_append(&app->response, text[4] ? text + 5 : ".");
    agent_review(app);
  }
  if (command) {
    buf_clear(&app->response);
    buf_append(&app->response, "RUN ");
    buf_append(&app->response, command);
    agent_review(app);
    buf_clear(&app->response);
    return;
  }
  if (!strncmp(text, "/read ", 6) || !strcmp(text, "/map") || !strncmp(text, "/map ", 5)) {
    buf_clear(&app->response);
    return;
  }
  hist_add(&app->hist, "user", text);
  web_cancel = 0;
  app->quit = false;
  app->cancel = false;
  for (int step = 0; step <= 8 && !app->quit && !app->cancel; step++) {
    app->notice[0] = 0;
    app->started_ms = now_ms();
    app->first_text_ms = -1;
    app->tokens = -1;
    app->eval_ns = 0;
    app->last_refresh = app->started_ms;
    app->thinking = false;
    app->generating = true;
    buf_clear(&app->response);
    render(app);
    bool ok = app->provider ? cloud_chat(app, &app->response) : ollama_chat(app, &app->response);
    app->generating = false;
    app->connected = ok;
    if (ok && app->response.len)
      hist_add(&app->hist, "assistant", app->response.data);
    if (!ok || app->cancel || !agent_review(app))
      break;
    render(app);
    if (step == 8)
      snprintf(app->notice, sizeof app->notice, "Continuation limit reached");
  }
  web_cancel = 0;
  buf_clear(&app->response);
  render(app);
}
static void *worker(void *unused) {
  (void)unused;
  App *app = web_app;
  for (;;) {
    pthread_mutex_lock(&web_mutex);
    while (web_job.type == JOB_NONE && !web_stopping)
      pthread_cond_wait(&web_cond, &web_mutex);
    if (web_stopping) {
      pthread_mutex_unlock(&web_mutex);
      break;
    }
    WebJob job = web_job;
    secure_wipe(&web_job, sizeof web_job);
    web_job.type = JOB_NONE;
    pthread_mutex_unlock(&web_mutex);
    if (job.type == JOB_CHAT)
      run_chat(app, job.text);
    else if (job.type == JOB_CONFIG) {
      int old = app->provider;
      bool selected = false;
      if (!strcmp(job.arg, "ollama")) {
        const char *allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./:-";
        if (strlen(job.arg2) < sizeof app->ollama.model &&
            strspn(job.arg2, allowed) == strlen(job.arg2) && !strcasestr(job.arg2, "cloud")) {
          app->provider = 0;
          snprintf(app->ollama.model, sizeof app->ollama.model, "%.127s", job.arg2);
          snprintf(selected_model, 128, "%.127s", job.arg2);
          selected = true;
        } else
          snprintf(app->notice, sizeof app->notice, "Invalid or disabled local model tag");
      } else {
        char select[152];
        snprintf(select, sizeof select, "%.23s %.127s", job.arg, job.arg2);
        selected = cloud_select(app, select);
      }
      if (selected) {
        if (old != app->provider)
          hist_wipe(&app->hist);
        app->connected = app->provider ? false : check_conn(app);
        snprintf(app->notice, sizeof app->notice, "%s · %s selected", provider_name(app->provider), app->ollama.model);
      }
    } else if (job.type == JOB_WORKSPACE) {
      if (files_open(app, job.text)) {
        hist_wipe(&app->hist);
        snprintf(app->notice, sizeof app->notice, "Workspace changed · chat cleared");
      }
    } else if (job.type == JOB_KEY) {
      const char *msg = cloud_web_set_key(job.arg, job.text, job.flag);
      snprintf(app->notice, sizeof app->notice, "%s", msg);
    } else if (job.type == JOB_VAULT) {
      const char *msg = cloud_web_unlock(job.text, job.arg, job.flag);
      snprintf(app->notice, sizeof app->notice, "%s", msg);
    } else if (job.type == JOB_LOCK) {
      cloud_web_lock();
      snprintf(app->notice, sizeof app->notice, "Vault locked · key material cleared");
    } else if (job.type == JOB_CLEAR) {
      hist_wipe(&app->hist);
      buf_clear(&app->response);
      snprintf(app->notice, sizeof app->notice, "Chat cleared");
    }
    secure_wipe(&job, sizeof job);
    pthread_mutex_lock(&web_mutex);
    web_busy = false;
    pthread_mutex_unlock(&web_mutex);
    render(app);
  }
  return NULL;
}

static bool is_lan_ipv4(uint32_t addr) {
  uint32_t ip = ntohl(addr);
  return (ip >> 24) == 10 || (ip >> 20) == 0xac1 || (ip >> 16) == 0xc0a8 ||
         (ip >> 16) == 0xa9fe || (ip >> 22) == 0x191 || (ip >> 24) == 127;
}
static bool add_web_listener(uint32_t ip) {
  for (size_t i = 0; i < web_listener_count; i++) {
    struct sockaddr_in current;
    socklen_t len = sizeof current;
    if (!getsockname(web_listeners[i], (struct sockaddr *)&current, &len) &&
        current.sin_addr.s_addr == ip)
      return true;
  }
  if (web_listener_count >= WEB_LISTENERS_MAX)
    return false;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return false;
  int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  struct sockaddr_in addr = {.sin_family = AF_INET,
                             .sin_port = htons((uint16_t)web_port),
                             .sin_addr.s_addr = ip};
  if (bind(fd, (struct sockaddr *)&addr, sizeof addr) || listen(fd, 16)) {
    close(fd);
    return false;
  }
  char iptext[INET_ADDRSTRLEN];
  if (!inet_ntop(AF_INET, &addr.sin_addr, iptext, sizeof iptext)) {
    close(fd);
    return false;
  }
  web_listeners[web_listener_count] = fd;
  snprintf(web_hosts[web_listener_count], sizeof web_hosts[0], "%s:%d", iptext, web_port);
  web_listener_count++;
  return true;
}
static bool is_ula_ipv6(const struct in6_addr *addr) {
  return (addr->s6_addr[0] & 0xfe) == 0xfc;
}
static bool peer_is_loopback(int fd) {
  struct sockaddr_storage peer;
  socklen_t len = sizeof peer;
  if (getpeername(fd, (struct sockaddr *)&peer, &len))
    return false;
  if (peer.ss_family == AF_INET)
    return (ntohl(((struct sockaddr_in *)&peer)->sin_addr.s_addr) >> 24) == 127;
  if (peer.ss_family == AF_INET6) {
    const struct in6_addr *ip = &((struct sockaddr_in6 *)&peer)->sin6_addr;
    if (IN6_IS_ADDR_LOOPBACK(ip))
      return true;
    if (IN6_IS_ADDR_V4MAPPED(ip)) {
      uint32_t v4;
      memcpy(&v4, &ip->s6_addr[12], sizeof v4);
      return (ntohl(v4) >> 24) == 127;
    }
  }
  return false;
}
static bool peer_is_local_lan(int fd) {
  struct sockaddr_storage peer;
  socklen_t len = sizeof peer;
  if (getpeername(fd, (struct sockaddr *)&peer, &len))
    return false;
  if (peer.ss_family == AF_INET)
    return is_lan_ipv4(((struct sockaddr_in *)&peer)->sin_addr.s_addr);
  if (peer.ss_family == AF_INET6) {
    const struct in6_addr *ip = &((struct sockaddr_in6 *)&peer)->sin6_addr;
    if (IN6_IS_ADDR_LOOPBACK(ip) || is_ula_ipv6(ip) ||
        (ip->s6_addr[0] == 0xfe && (ip->s6_addr[1] & 0xc0) == 0x80))
      return true;
    if (IN6_IS_ADDR_V4MAPPED(ip)) {
      uint32_t v4;
      memcpy(&v4, &ip->s6_addr[12], sizeof v4);
      return is_lan_ipv4(v4);
    }
  }
  return false;
}
static bool add_web_listener6(const struct in6_addr *ip) {
  for (size_t i = 0; i < web_listener_count; i++) {
    struct sockaddr_in6 current;
    socklen_t len = sizeof current;
    if (!getsockname(web_listeners[i], (struct sockaddr *)&current, &len) &&
        current.sin6_family == AF_INET6 && !memcmp(&current.sin6_addr, ip, sizeof *ip))
      return true;
  }
  if (web_listener_count >= WEB_LISTENERS_MAX)
    return false;
  int fd = socket(AF_INET6, SOCK_STREAM, 0);
  if (fd < 0)
    return false;
  int yes = 1, only = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &only, sizeof only);
  struct sockaddr_in6 addr = {.sin6_family = AF_INET6,
                              .sin6_port = htons((uint16_t)web_port),
                              .sin6_addr = *ip};
  if (bind(fd, (struct sockaddr *)&addr, sizeof addr) || listen(fd, 16)) {
    close(fd);
    return false;
  }
  char iptext[INET6_ADDRSTRLEN], host[64];
  if (!inet_ntop(AF_INET6, ip, iptext, sizeof iptext)) {
    close(fd);
    return false;
  }
  snprintf(host, sizeof host, "[%s]:%d", iptext, web_port);
  web_listeners[web_listener_count] = fd;
  snprintf(web_hosts[web_listener_count], sizeof web_hosts[0], "%s", host);
  web_listener_count++;
  return true;
}

static bool create_web_listeners(void) {
  add_web_listener(htonl(INADDR_LOOPBACK));
  struct ifaddrs *all = NULL;
  if (!getifaddrs(&all)) {
    for (struct ifaddrs *it = all; it; it = it->ifa_next) {
      if (!it->ifa_addr || !(it->ifa_flags & IFF_UP))
        continue;
      if (it->ifa_addr->sa_family == AF_INET) {
        struct sockaddr_in *addr = (struct sockaddr_in *)it->ifa_addr;
        if (is_lan_ipv4(addr->sin_addr.s_addr) &&
            addr->sin_addr.s_addr != htonl(INADDR_LOOPBACK))
          add_web_listener(addr->sin_addr.s_addr);
      } else if (it->ifa_addr->sa_family == AF_INET6) {
        struct sockaddr_in6 *addr = (struct sockaddr_in6 *)it->ifa_addr;
        if (is_ula_ipv6(&addr->sin6_addr))
          add_web_listener6(&addr->sin6_addr);
      }
    }
    freeifaddrs(all);
  }
  return web_listener_count > 0;
}

int web_session(int argc, char **argv) {
  App app = {0};
  web_mode = true;
  buf_init(&app.response);
  buf_init(&app.frame);
  hist_init(&app.hist);
  input_init(&app.input);
  snprintf(app.ollama.host, sizeof app.ollama.host, "%s", DEFAULT_HOST);
  app.ollama.port = getenv("OLLAMA_PORT") ? atoi(getenv("OLLAMA_PORT")) : DEFAULT_PORT;
  snprintf(app.ollama.model, sizeof app.ollama.model, "%s", DEFAULT_MODEL);
  const char *m = getenv("OLLAMA_MODEL");
  if (m && *m)
    snprintf(app.ollama.model, sizeof app.ollama.model, "%s", m);
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--web-port") && i + 1 < argc)
      web_port = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--web-proxy") || !strcmp(argv[i], "--cloudflare-tunnel"))
      web_proxy_mode = true;
    else if (!strcmp(argv[i], "--model") && i + 1 < argc)
      snprintf(app.ollama.model, sizeof app.ollama.model, "%s", argv[++i]);
    else if (!strcmp(argv[i], "--port") && i + 1 < argc)
      app.ollama.port = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--wipe") && i + 1 < argc) {
      int seconds = atoi(argv[++i]);
      if (seconds > 0)
        app.wipe_deadline = now_ms() + (int64_t)seconds * 1000;
    }
  }
  if (web_port < 1024 || web_port > 65535) {
    fputs("Web port must be between 1024 and 65535.\n", stderr);
    return 2;
  }
  if (private_port || service_port) {
    strcpy(app.ollama.host, "127.0.0.1");
    app.ollama.port = private_port ? private_port : service_port;
  }
  if (!strcmp(app.ollama.host, "localhost"))
    strcpy(app.ollama.host, "127.0.0.1");
  if (strcmp(app.ollama.host, "127.0.0.1") && strcmp(app.ollama.host, "::1")) {
    fputs("Only numeric loopback Ollama endpoints are permitted.\n", stderr);
    return 2;
  }
  if (selected_model && selected_model[0])
    snprintf(app.ollama.model, sizeof app.ollama.model, "%s", selected_model);
  if (!create_web_listeners()) {
    fputs("Could not bind the browser server to any local interface.\n", stderr);
    return 1;
  }
  unsigned char random[24];
  static const char hex[] = "0123456789abcdef";
  if (RAND_bytes(random, sizeof random) != 1) {
    fputs("Could not create web session token.\n", stderr);
    for (size_t i = 0; i < web_listener_count; i++)
      close(web_listeners[i]);
    web_listener_count = 0;
    return 1;
  }
  for (size_t i = 0; i < sizeof random; i++) {
    web_token[i * 2] = hex[random[i] >> 4];
    web_token[i * 2 + 1] = hex[random[i] & 15];
  }
  web_token[48] = 0;
  secure_wipe(random, sizeof random);
  web_app = &app;
  app.connected = check_conn(&app);
  if (!app.connected)
    snprintf(app.notice, sizeof app.notice, "Ollama not reachable at %.100s:%d", app.ollama.host, app.ollama.port);
  if (cloud_auto())
    snprintf(app.notice, sizeof app.notice, "Vault unlocked on this device");
  publish_state(&app);
  pthread_t thread;
  if (pthread_create(&thread, NULL, worker, NULL)) {
    fputs("Could not start web worker.\n", stderr);
    for (size_t i = 0; i < web_listener_count; i++)
      close(web_listeners[i]);
    web_listener_count = 0;
    return 1;
  }
  puts("Nix-AI browser UI listening on these local addresses:");
  for (size_t i = 0; i < web_listener_count; i++)
    printf("  http://%s/\n", web_hosts[i]);
  puts("Access code (required in browser):");
  puts(web_token);
  printf("SSH tunnel example: ssh -L %d:127.0.0.1:%d user@host\n", web_port, web_port);
  if (web_proxy_mode)
    puts("Private-peer proxy mode enabled. Protect public tunnels with an identity/access policy.");
  fflush(stdout);
  while (!web_stopping) {
    struct pollfd ready[WEB_LISTENERS_MAX];
    for (size_t i = 0; i < web_listener_count; i++)
      ready[i] = (struct pollfd){.fd = web_listeners[i], .events = POLLIN};
    int count = poll(ready, web_listener_count, 500);
    if (count < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    for (size_t i = 0; i < web_listener_count; i++) {
      if (!(ready[i].revents & POLLIN))
        continue;
      int fd = accept(web_listeners[i], NULL, NULL);
      if (fd < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
          continue;
        continue;
      }
      if (!peer_is_local_lan(fd)) {
        error_reply(fd, 403, "LAN clients only");
        close(fd);
        continue;
      }
      struct timeval timeout = {.tv_sec = 5};
      setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
      bool local_peer = peer_is_local_lan(fd);
      Request req = {.fd = fd,
                     .loopback_client = peer_is_loopback(fd),
                     .local_lan_client = local_peer};
      if (receive_request(fd, &req))
        handle(&req);
      else
        error_reply(fd, 400, "Malformed or oversized HTTP request");
      close(fd);
      secure_wipe(req.body, sizeof req.body);
    }
  }
  pthread_mutex_lock(&web_mutex);
  web_stopping = true;
  pthread_cond_broadcast(&web_cond);
  pthread_mutex_unlock(&web_mutex);
  for (size_t i = 0; i < web_listener_count; i++) {
    shutdown(web_listeners[i], SHUT_RDWR);
    close(web_listeners[i]);
    web_listeners[i] = -1;
  }
  web_listener_count = 0;
  pthread_join(thread, NULL);
  hist_wipe(&app.hist);
  buf_clear(&app.response);
  cloud_cleanup();
  hist_free(&app.hist);
  input_free(&app.input);
  buf_free(&app.response);
  buf_free(&app.frame);
  free(web_state);
  web_state = NULL;
  web_app = NULL;
  web_mode = false;
  return 0;
}
