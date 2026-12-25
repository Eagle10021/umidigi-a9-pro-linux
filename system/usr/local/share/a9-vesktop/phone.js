/* a9-phone: slides between the lists and the chat when Discord is as narrow as a phone. The pages themselves are in phone.css. */
;(() => {
  const narrow = matchMedia("(max-width: 600px)");
  const pages = () => document.querySelector('[class*="sidebarList_"]')?.closest('[class*="content_"]');
  const go = chat => { const p = pages(); p?.scrollTo({ left: chat ? p.clientWidth : 0, behavior: "smooth" }); };
  addEventListener("click", e => {
    if (!narrow.matches || !(e.target instanceof Element)) return;
    if (e.target.closest('[class*="backForwardButtons_"]')) return go(false);
    const side = e.target.closest('[class*="modalContentInner_"] > * > [class*="sidebar_"]'), edge = side?.getBoundingClientRect();
    if (side && e.clientX > edge.right - 56 && e.clientY < edge.top + 48) return void side.parentElement.querySelector('[class*="contentHeader_"] [aria-label="Close"]')?.click();
    const topic = e.target.closest('[class*="modalContentInner_"] [class*="navScroller_"] [role]'), book = topic?.closest('[class*="modalContentInner_"]')?.firstElementChild;
    if (book) return void setTimeout(() => book.scrollTo({ left: book.clientWidth, behavior: "smooth" }), 60);
    const p = pages(), list = e.target.closest('[class*="sidebarList_"], [class*="guilds_"]');
    if (!p || !list || e.target.closest('button, [role="button"]:not([data-list-item-id])')) return;
    // a channel, a conversation, Friends and the like: whatever leads to another page of the chat side
    if (list.matches('[class*="sidebarList_"]') && e.target.closest('a[href^="/"], [data-list-item-id^="channels___"], [data-list-item-id^="private-channels"]')) setTimeout(go, 60, true);
  }, true);
  addEventListener("scroll", e => {
    const p = pages(); if (e.target === p) document.documentElement.classList.toggle("a9-chat", p.scrollLeft > p.clientWidth / 2);
  }, true);
})();
