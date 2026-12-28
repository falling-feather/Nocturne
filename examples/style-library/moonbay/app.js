const save = document.querySelector('#saveMoment');
const toast = document.querySelector('#toast');
let toastTimer;
function notify(text) { toast.textContent = text; toast.hidden = false; clearTimeout(toastTimer); toastTimer = setTimeout(() => { toast.hidden = true; }, 2400); }
save.addEventListener('click', () => { const saved = save.getAttribute('aria-pressed') !== 'true'; save.setAttribute('aria-pressed', String(saved)); save.textContent = saved ? '已收藏此刻' : '收藏此刻'; notify(saved ? '这一页月光，已为你留下。' : '已取消收藏。'); });
document.querySelectorAll('[data-filter]').forEach(button => button.addEventListener('click', () => {
  const filter = button.dataset.filter;
  document.querySelectorAll('[data-filter]').forEach(item => item.setAttribute('aria-pressed', String(item === button)));
  let count = 0;
  document.querySelectorAll('[data-category]').forEach(item => { item.hidden = filter !== 'all' && item.dataset.category !== filter; if (!item.hidden) count++; });
  document.querySelector('#filterResult').textContent = filter === 'all' ? '三处风景，等一次出发。' : `找到 ${count} 处${filter === 'coast' ? '海岸' : '山林'}风景。`;
}));
const dialog = document.querySelector('#destinationDialog');
const detailTitle = document.querySelector('#detailTitle');
const detailText = document.querySelector('#detailText');
const detailTag = document.querySelector('#detailTag');
const keep = document.querySelector('#keepDestination');
const detailNote = document.querySelector('#detailNote');
const destinations = {
  moonbay: ['月湾海岸', '海岸 · 慢旅行', '等风慢下来，再沿着石阶走向海边。月湾适合没有行程表的夜晚：听一会儿潮声，记下远处的灯，给自己留一段安静的时间。'],
  forest: ['雾林小屋', '山林 · 周末', '从林间小路走到屋前，让热茶的香气驱散山雾。这里没有急着完成的事，只有松林、微光和一页还没写完的旅途札记。'],
  lighthouse: ['潮汐灯塔', '海岸 · 夜色', '在天黑前走到灯塔下，等第一束灯光划过海面。沿岸的石径通向归途，潮声提醒我们：有些风景，值得多停留片刻。']
};
function openDetail(title, tag, text, canKeep = true) { detailTitle.textContent = title; detailTag.textContent = tag; detailText.textContent = text; keep.hidden = !canKeep; detailNote.textContent = ''; dialog.showModal(); }
document.querySelectorAll('[data-destination]').forEach(button => button.addEventListener('click', () => { const [title, tag, text] = destinations[button.dataset.destination]; openDetail(title, tag, text); }));
document.querySelector('#closeDetail').addEventListener('click', () => dialog.close());
dialog.addEventListener('click', event => { if (event.target === dialog) { const bounds = dialog.getBoundingClientRect(); if (event.clientX < bounds.left || event.clientX > bounds.right || event.clientY < bounds.top || event.clientY > bounds.bottom) dialog.close(); } });
keep.addEventListener('click', () => { detailNote.textContent = `已记下「${detailTitle.textContent}」。这是纯前端演示，本次预览关闭后不保存行程。`; });
const journal = () => openDetail('把旅途，写成一页月光', '旅途札记 · 第 01 页', '离开喧闹的街道，沿海岸走一段不赶时间的路。把见过的灯、听过的潮声和想到的一句话留下，就足够成为今天的札记。', false);
document.querySelector('#journalNav').addEventListener('click', journal);
document.querySelector('#journalHero').addEventListener('click', journal);
document.querySelector('#aboutNav').addEventListener('click', () => openDetail('关于月湾旅记', '夜航前端风格库 · 测试项目', '这是根据原创生成参考稿复刻的静态网页，用于展示图片素材、前端阶段和夜航内嵌网页预览。所有交互均在本地运行，不连接后端服务。', false));
