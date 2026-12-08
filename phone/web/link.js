// SPDX-License-Identifier: GPL-3.0-or-later
//
// The page's requests to the helper: the /state poll and the transport
// presses. No DOM; the page injects fetch, the timers and who is told.
const SonoraLink = (() => {
  const TIMEOUT_MS = 3000;

  // deps: base, fetch(url, options), after(ms, run), cancel(timer),
  //       onReply(line), onLost(), onExpired()
  return function link(deps) {
    let sent = 0, told = 0, polling = false, stopped = false;

    async function answer(path, post) {
      const abort = new AbortController();
      const timer = deps.after(TIMEOUT_MS, () => abort.abort());
      try {
        const response = await deps.fetch(deps.base + path, {
          method: post ? 'POST' : 'GET', cache: 'no-store', headers: post ? { 'X-Sonora': '1' } : {},
          signal: abort.signal,
        });
        if (response.status === 404) return { expired: true };
        if (!response.ok) return {};
        return { line: (await response.text()).trim() };
      } catch (error) {
        return {};
      } finally {
        deps.cancel(timer);
      }
    }

    async function request(path, post) {
      const number = ++sent;
      const { line, expired } = await answer(path, post);
      if (stopped) return;
      if (expired) {
        stopped = true;
        deps.onExpired();
        return;
      }
      // A reply that a later request's has overtaken describes the past.
      if (number < told) return;
      told = number;
      if (line === undefined) deps.onLost(); else deps.onReply(line);
    }

    return {
      // One at a time: a slow network must not pile up requests.
      async poll() {
        if (stopped || polling) return;
        polling = true;
        try { await request('/state', false); } finally { polling = false; }
      },
      // A press never waits for a poll.
      command: path => (stopped ? Promise.resolve() : request(path, true)),
      stop() { stopped = true; },
    };
  };
})();
if (typeof module !== 'undefined') module.exports = SonoraLink;
