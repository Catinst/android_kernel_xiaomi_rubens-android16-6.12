'use strict';
const el = id => document.getElementById(id);
const put = (id, text) => { el(id).textContent = text; };
const legacyWatermarks = ['logicalStart','logicalStop','poolStart','poolStop','target'];
const memoryWatermarks = ['memStart','memMid','memCritical','memStop'];
const fieldsV3 = [...legacyWatermarks,'quota','mode','batch','codec'];
const fieldsV4 = ['enabled',...legacyWatermarks,'quota','batch',...memoryWatermarks,'cpuBusy','coldProfile','strength','codec'];
const defaultsV3 = '667 600 250 200 150 0 2 512 zstd'.split(' ');
const defaultsV4 = '4 1 667 600 250 200 150 0 512 850 900 950 800 600 2 2 zstd'.split(' ');
const modes = ['关闭','保守','均衡','积极'];
const coldProfiles = ['—','谨慎','均衡','积极'];
const strengths = ['—','轻','中','强'];
const tiers = ['无内存需求','轻度','中度','临界'];
const deferReasons = ['可准入','已禁用','无有效样本或样本过期','I/O 忙','CPU 忙','本窗口额度不足','I/O 错误退避','日配额不足'];
const vmFields = ['swappiness','cluster'];
const memoryFields = [
  ['MemTotal','MemTotal'], ['MemFree','MemFree'], ['MemAvailable','MemAvailable'],
  ['Buffers','Buffers'], ['Cached','Cached'], ['SwapCached','SwapCached'],
  ['Active','Active'], ['Inactive','Inactive'], ['Active(anon)','Active(anon)'],
  ['Inactive(anon)','Inactive(anon)'], ['Active(file)','Active(file)'], ['Inactive(file)','Inactive(file)'],
  ['Unevictable','Unevictable'], ['Mlocked','Mlocked'], ['SwapTotal','SwapTotal'],
  ['SwapFree','SwapFree'], ['Dirty','Dirty'], ['Writeback','Writeback'],
  ['AnonPages','AnonPages'], ['Mapped','Mapped'], ['Shmem','Shmem'],
  ['KReclaimable','KReclaimable'], ['Slab','Slab'], ['SReclaimable','SReclaimable'],
  ['SUnreclaim','SUnreclaim'], ['KernelStack','KernelStack'], ['ShadowCallStack','ShadowCallStack'],
  ['PageTables','PageTables'], ['SecPageTables','SecPageTables'], ['CommitLimit','CommitLimit'],
  ['Committed_AS','Committed_AS'], ['VmallocTotal','VmallocTotal'], ['VmallocUsed','VmallocUsed'],
  ['VmallocChunk','VmallocChunk'], ['Percpu','Percpu'], ['AnonHugePages','AnonHugePages'],
  ['ShmemHugePages','ShmemHugePages'], ['ShmemPmdMapped','ShmemPmdMapped'],
  ['FileHugePages','FileHugePages'], ['FilePmdMapped','FilePmdMapped'],
  ['CmaTotal','CmaTotal'], ['CmaFree','CmaFree']
];
const values = ids => ids.map(id => el(id).value);
const uint = (s, lo, hi) => typeof s === 'string' && /^(0|[1-9][0-9]{0,6})$/.test(s) && +s >= lo && +s <= hi;
let data = null, busy = false, sequence = 0, editing = false, vmEditing = false, readError = false;
const currentFields = () => data?.abi === '4' ? fieldsV4 : fieldsV3;
const formPolicy = () => data?.abi === '4' ? ['4',...values(fieldsV4)] : values(fieldsV3);

function bytes(n) {
  if (!Number.isFinite(n) || n < 0) return '—';
  const units = ['B','KiB','MiB','GiB','TiB','PiB'];
  let i = 0;
  while (n >= 1024 && i < units.length - 1) { n /= 1024; i++; }
  return n.toFixed(i ? 2 : 0) + ' ' + units[i];
}

function renderMemory(d) {
  const grid = el('memoryGrid');
  if (!grid) return;
  grid.textContent = '';
  for (const [key, label] of memoryFields) {
    const item = document.createElement('div');
    item.textContent = label;
    const value = document.createElement('b');
    value.textContent = Object.prototype.hasOwnProperty.call(d, key) ? bytes(Number(d[key]) * 1024) : '—';
    item.appendChild(value);
    grid.appendChild(item);
  }
}

function policyV3Error(v) {
  if (v.length !== 9 || !v.slice(0,5).every(s => uint(s,1,1000))) return '阈值和容量目标须为 1–1000 的整数';
  if (+v[0] <= +v[1] || +v[2] <= +v[3]) return '两组启动高值都须大于对应的停止低值';
  if (!uint(v[5],0,1048576)) return '每日配额须为 0–1048576 MiB 的整数';
  if (!uint(v[6],0,3)) return '请选择冷页策略';
  if (!uint(v[7],1,512)) return '扫描上限须为 1–512 的整数';
  if (!['zstd','lz4'].includes(v[8])) return '请选择 ZSTD 或 LZ4';
  return '';
}

function policyV4Error(v) {
  if (v.length !== 17 || v[0] !== '4' || !uint(v[1],0,1)) return '请选择是否启用主动回写';
  if (!uint(v[15],1,3)) return '请选择回写力度';
  const legacyError = policyV3Error([...v.slice(2,8),v[15],v[8],v[16]]);
  if (legacyError) return legacyError;
  if (!v.slice(9,13).every(s => uint(s,1,999)) || !(+v[12] < +v[9] && +v[9] < +v[10] && +v[10] < +v[11])) {
    return '内存水位须满足 1 ≤ 停止 < 轻度 < 中度 < 临界 < 1000';
  }
  if (!uint(v[13],100,1000)) return 'CPU 忙阈值须为 100–1000 的整数';
  if (!uint(v[14],1,3)) return '请选择冷度';
  return '';
}
const activePolicyError = v => data?.abi === '4' ? policyV4Error(v) : policyV3Error(v);

// The only bridge into root. Do not pass through arbitrary actions, paths or options.
function command(action, args) {
  if (['status','enable','pause','disable'].includes(action) && args.length === 0) return action;
  if (action === 'vm' && args.length === 2 && uint(args[0],0,200) && uint(args[1],0,7)) return `vm ${args.join(' ')}`;
  if (action === 'apply' && !policyV3Error(args)) return `apply ${args.join(' ')}`;
  if (action === 'apply-v4' && !policyV4Error(args)) return `apply-v4 ${args.join(' ')}`;
  throw Error('命令或参数无效');
}
function exec(action, args) {
  const op = command(action, args);
  return new Promise((resolve,reject) => {
    if (!window.ksu?.exec) return reject(Error('请从 KernelSU 模块页面打开'));
    const cb = 'mcResult' + (++sequence) + '_' + Date.now();
    const timer = setTimeout(() => {
      delete window[cb];
      reject(Error('命令超时，结果未知。请刷新核对，避免重复操作'));
    }, 20000);
    window[cb] = (code,out,err) => {
      clearTimeout(timer);
      delete window[cb];
      if (code !== 0 && code !== '0') reject(Error(String(err || out || '操作失败').slice(0,220)));
      else resolve(String(out || ''));
    };
    try { window.ksu.exec('M=/data/adb/modules/Aurora_Add_on/mcctl.sh; [ -f "$M" ] || M=/data/adb/modules/memcomp_webui/mcctl.sh; /system/bin/sh "$M" ' + op, '{}', cb); }
    catch (err) { clearTimeout(timer); delete window[cb]; reject(err); }
  });
}

function parse(raw) {
  const d = Object.create(null);
  for (const line of raw.split('\n')) {
    const i = line.indexOf('=');
    if (i > 0) {
      const key = line.slice(0,i);
      if (Object.prototype.hasOwnProperty.call(d,key)) throw Error('内核状态中有重复字段');
      d[key] = line.slice(i+1);
    }
  }
  if (!d.codec || !/^\d+\s+\d+\s+\d+$/.test(d.stat) || d.swap === undefined || !+d.MemTotal) throw Error('内核数据不完整');
  if (d.abi === '4') {
    d.live = (d.policy_v4 + ' ' + d.codec).split(' ');
    if (policyV4Error(d.live) || d.wb_abi !== '4') throw Error('R4 内核策略格式异常');
  } else if (d.abi === '3') {
    d.live = (d.policy + ' ' + d.codec).split(' ');
    if (policyV3Error(d.live)) throw Error('R3 内核策略格式异常');
  } else if (d.abi !== '2' || d.codec !== 'zstd') throw Error('未检测到完整的 R2 / R3 / R4 接口');
  return d;
}

function renderPolicy(d) {
  const r4 = d.abi === '4';
  const mode = r4 ? d.live[1] : d.live[6];
  const limit = +d.live[r4 ? 7 : 5] * 1048576, charged = Number(d.wb_charged_bytes);
  const gate = mode === '0' ? '主动回写关闭' : r4 && uint(d.wb_tier,1,3) ? tiers[d.wb_tier] :
    d.wb_gate_open === '1' ? '池水位已触发' : d.wb_gate_open === '0' ? '等待阈值' : '—';
  put('gate', gate);
  put('resident', bytes(d.wb_resident_entries * 4096));
  put('liveMode', r4 ? `${coldProfiles[d.live[14]]} · ${strengths[d.live[15]]}` : modes[mode]);
  if (r4) {
    const permille = v => uint(v,0,1000) ? (+v / 10).toFixed(1)+'%' : '—';
    put('tier', tiers[d.wb_tier] ?? '—');
    put('memoryLoad', permille(d.wb_memory_permille));
    put('cpuLoad', permille(d.wb_cpu_permille) + (d.wb_cpu_busy === '1' ? ' · 忙' : ''));
    put('ioWait', permille(d.wb_iowait_permille));
    put('defer', deferReasons[d.wb_defer_reason] ?? (uint(d.wb_defer_reason,0,999) ? '未知 ('+d.wb_defer_reason+')' : '—'));
    put('windowBudget', bytes(Number(d.wb_window_remaining_bytes)));
    put('coldSeconds', uint(d.wb_cold_seconds,0,999) ? d.wb_cold_seconds+' 秒' : '—');
    for (const [id,key] of Object.entries({nativeSubmit:'vm_write_pages',transportSubmit:'memcomp_submit_pages',totalSubmit:'swap_submit_pages'})) {
      put(id, bytes(d['wb_'+key] * 4096));
    }
  }
  put('usageToday', bytes(charged) + ' / ' + (limit ? bytes(limit) : '不限'));
  el('dailyBar').hidden = !limit || !Number.isFinite(charged);
  el('dailyBar').value = limit && Number.isFinite(charged) ? Math.min(1,charged/limit) : 0;
  put('dailyNote', !limit || !Number.isFinite(charged) ? '' : charged >= limit ? '今日配额已用完' : '剩余 ' + bytes(limit-charged));
  for (const [id,key] of Object.entries({packedOut:'packed_write_pages',packedIn:'packed_read_pages',rawOut:'raw_write_pages',rawIn:'raw_read_pages'})) {
    put(id, bytes(d['wb_'+key] * 4096));
  }
  put('payload', bytes(+d.wb_packed_write_bytes));
  for (const [id,key] of Object.entries({writeObjects:'packed_write_objects',readObjects:'packed_read_objects',hits:'packed_cache_hits',writeErrors:'write_errors',readErrors:'read_errors',denied:'quota_denied'})) {
    put(id, d['wb_'+key] ?? '—');
  }
  const day = new Date(d.wb_day * 86400000);
  put('quotaDay', Number.isFinite(day.getTime()) ? day.toISOString().slice(0,10) : '—');
  put('memTotal', bytes(d.MemTotal * 1024));
  const saved = d.saved === 'invalid' ? '已存策略无效，自动启用将中止。请重新保存。' :
    d.saved === 'none' ? (r4 ? '暂未保存。首次启用将先恢复配额，再启用默认策略。' : '暂未保存，当前为内核设置。') :
    r4 && d.saved_source === 'policy-v3' ? '检测到 R3 设置，启用时会补齐 R4 默认字段并迁移。' :
    d.saved === d.live.join(' ') ? '当前设置与已存策略一致。' : '内核设置与已存策略不同，下次启用时会恢复已存策略。';
  put('policyState', saved);
  if (!editing) fill(d.live);
  else updateHints();
}

function render(raw, d) {
  const [logical, compressed, pool] = d.stat.split(/\s+/).map(Number);
  const [total, used, prio] = d.swap ? d.swap.split(/\s+/).map(Number) : [0,0,0];
  const enabled = !!(Number(d.lru) & 1);
  const clean = d.others === '0' && d.zram === '0';
  const ready = clean && enabled && total === 4194300;
  put('abi', '· R' + d.abi);
  put('state', ready ? '交换区就绪' : d.swap || !clean ? '请检查交换区' : '仅内存');
  el('state').classList.toggle('warn', !ready);
  put('algorithm', d.codec.toUpperCase());
  put('ratio', logical > 0 && compressed >= 0 ? (compressed/logical*100).toFixed(1)+'%' : '—');
  for (const [id,n] of Object.entries({logical,compressed,pool,available:d.MemAvailable*1024,out:d.pswpout*4096,in:d.pswpin*4096})) put(id,bytes(n));
  renderMemory(d);
  put('lru', enabled ? '开启' : '关闭');
  put('psi', d.psi_some === undefined ? '—' : d.psi_some+'%');
  put('backend', total ? '优先级 '+prio : '未启用');
  el('bar').value = total ? used/total : 0;
  put('usage', total ? bytes(used*1024)+' / '+bytes(total*1024) : '未挂入');
  put('auto', d.autostart === '1' ? '自启已开' : '自启已暂停');
  put('last', d.last === 'unknown' ? '' : d.last);
  put('diag',raw);
  if (!vmEditing) for (const key of vmFields) el(key).value = d[key];
  const r4 = d.abi === '4', r3 = d.abi === '3', configurable = r3 || r4;
  document.querySelectorAll('.r3').forEach(x => { x.hidden = !configurable; });
  document.querySelectorAll('.r3-only').forEach(x => { x.hidden = !r3; });
  document.querySelectorAll('.r4').forEach(x => { x.hidden = !r4; });
  el('compat').hidden = r4;
  put('compat', r3 ? 'R3 兼容模式 · 使用原版主动回写策略。' : r4 ? '' : 'R2 兼容模式 · 可管理交换区与系统参数。回写策略、算法切换和打包统计需要 R3 或 R4 内核。');
  if (configurable) renderPolicy(d);
  put('stamp', new Date().toLocaleTimeString()+' 更新 · 仅前台采样');
}

function updateHints() {
  if (!data?.live) return;
  const v = formPolicy();
  editing = v.join(' ') !== data.live.join(' ');
  put('dirty', editing ? '未应用' : '当前参数');
  put('validation', activePolicyError(v));
  put('hintMode', data.abi === '4' ? (v[1] === '0' ? '关闭主动回写，保留内存压缩和普通换页。' : '') : [
    '关闭主动回写，保留内存压缩和普通换页。',
    '回收窗口的回写额度减半，优先减少写入。',
    '沿用原生回写额度，近期访问过的页可获得第二次机会。',
    '回收窗口的回写额度加倍，优先释放内存。'
  ][v[6]] || '');
  [...legacyWatermarks,...memoryWatermarks].forEach(key => {
    const val = el(key).value;
    const hint = uint(val,1,memoryWatermarks.includes(key) ? 999 : 1000) ? (+val/10).toFixed(1)+'% · '+bytes(data.MemTotal*1024*val/1000) : '—';
    put(key+'Hint',hint);
  });
  const cpu = el('cpuBusy').value;
  put('cpuBusyHint', uint(cpu,100,1000) ? (+cpu/10).toFixed(1)+'%' : '—');
}
function fill(v) {
  const offset = data?.abi === '4' ? 1 : 0;
  currentFields().forEach((id,i) => { el(id).value = v[i+offset]; });
  updateHints();
}
function controls() {
  const locked = busy || !data;
  for (const key of ['enable','pause','disable','save','confirm']) el(key).disabled = locked;
  for (const key of ['apply','defaults','revert']) el(key).disabled = locked || !data?.live;
  el('refresh').disabled = busy;
}
function message(text, warning) {
  put('msg',text);
  el('msg').classList.toggle('warn',warning);
}
async function request(action = 'status', args = []) {
  if (busy || (action === 'status' && document.hidden)) return;
  busy = true;
  controls();
  try {
    const raw = await exec(action,args);
    const d = parse(raw);
    if (action === 'apply' || action === 'apply-v4') {
      if (d.saved !== args.join(' ') || d.live?.join(' ') !== d.saved) throw Error('策略回读不一致，请刷新核对');
      editing = formPolicy().join(' ') !== d.saved;
    }
    if (action === 'vm') vmEditing = values(vmFields).join(' ') !== args.join(' ');
    if (data && data.abi !== d.abi) editing = false;
    data = d;
    render(raw,d);
    if (action !== 'status') message(d.last || '已回读内核数据',false);
    else if (readError) message('',false);
    readError = false;
  } catch (err) {
    data = null;
    readError = action === 'status';
    message(err.message,true);
    put('state','需核对');
    el('state').classList.add('warn');
  } finally {
    busy = false;
    controls();
  }
}

for (const key of new Set([...fieldsV3,...fieldsV4])) el(key).oninput = updateHints;
for (const key of vmFields) el(key).oninput = () => { vmEditing = true; put('vmNote',''); };
el('defaults').onclick = () => fill(data.abi === '4' ? defaultsV4 : defaultsV3);
el('revert').onclick = () => fill(data.live);
el('apply').onclick = () => {
  const v = formPolicy(), error = activePolicyError(v);
  put('validation',error);
  if (!error) request(data.abi === '4' ? 'apply-v4' : 'apply',v);
};
el('save').onclick = () => {
  const v = values(vmFields);
  if (!uint(v[0],0,200) || !uint(v[1],0,7)) return put('vmNote','请输入范围内的十进制整数');
  put('vmNote','');
  request('vm',v);
};
el('refresh').onclick = () => request();
el('enable').onclick = () => request('enable');
el('pause').onclick = () => request('pause');
el('disable').onclick = () => el('dialog').showModal();
el('cancel').onclick = () => el('dialog').close();
el('confirm').onclick = () => { el('dialog').close(); request('disable'); };
const tabs = ['home','tune','io'];
for (const tab of tabs) el('tab-'+tab).onclick = () => {
  for (const item of tabs) {
    el(item).hidden = item !== tab;
    el('tab-'+item).setAttribute('aria-pressed', String(item === tab));
  }
};
request();
document.addEventListener('visibilitychange', () => { if (!document.hidden && !el('dialog').open) request(); });
setInterval(() => { if (!document.hidden && !el('dialog').open) request(); },10000);
