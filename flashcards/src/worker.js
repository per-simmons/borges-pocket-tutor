import page from './page.html';
import notesPage from './notes.html';

const HEADERS = {
  'cache-control': 'no-store',
  'x-robots-tag': 'noindex, nofollow',
  'referrer-policy': 'no-referrer',
  'x-content-type-options': 'nosniff',
};
const json = (body, status = 200) => Response.json(body, { status, headers: HEADERS });

const text = (v, max) => (typeof v === 'string' ? v : '').normalize('NFC').replace(/\s+/g, ' ').trim().slice(0, max);

/* "El laburo", "laburo" and "¡Laburo!" are one word. "el papa" (pope) and "la papa" (potato) are two.
   Accents are kept, because año and ano are very different things. */
export function wordKey(spanish) {
  let base = spanish.toLowerCase().replace(/^[\s¿¡"'“”‘’«».,;:!?…]+|[\s¿¡"'“”‘’«».,;:!?…]+$/g, '');
  const article = base.match(/^(el|los|un|unos|la|las|una|unas)\s+(.+)$/);
  if (!article) return { base, gender: '' };
  return { base: article[2], gender: /^(la|las|una|unas)$/.test(article[1]) ? 'f' : 'm' };
}

async function saveWord(db, body) {
  const spanish = text(body.spanish, 120), english = text(body.english, 200), sentence = text(body.sentence, 500);
  const { base, gender } = wordKey(spanish);
  if (!base || !english) return json({ ok: false, error: 'Both "spanish" and "english" are required.' }, 400);
  const now = new Date().toISOString();
  // batch() runs as one transaction, so two misses arriving together both count.
  const [updated, inserted] = await db.batch([
    db.prepare(`UPDATE words SET misses = misses + 1, last_missed = ?1, sentence = CASE WHEN ?2 = '' THEN sentence ELSE ?2 END
      WHERE id = (SELECT id FROM words WHERE base = ?3 AND (gender = ?4 OR gender = '' OR ?4 = '') ORDER BY gender = ?4 DESC, id LIMIT 1)
      RETURNING spanish, misses`).bind(now, sentence, base, gender),
    db.prepare(`INSERT INTO words (base, gender, spanish, english, sentence, first_missed, last_missed)
      SELECT ?1, ?2, ?3, ?4, ?5, ?6, ?6
      WHERE NOT EXISTS (SELECT 1 FROM words WHERE base = ?1 AND (gender = ?2 OR gender = '' OR ?2 = ''))
      RETURNING spanish, misses`).bind(base, gender, spanish, english, sentence, now),
  ]);
  const row = updated.results[0] || inserted.results[0];
  return json({ ok: true, status: updated.results[0] ? 'counted another miss' : 'added', spanish: row.spanish, misses: row.misses });
}

async function saveLesson(db, body) {
  const notes = (typeof body.notes === 'string' ? body.notes : '').normalize('NFC').trim().slice(0, 5000);
  if (!notes) return json({ ok: false, error: '"notes" is required.' }, 400);
  const trouble = (typeof body.trouble === 'string' ? body.trouble : '').normalize('NFC').trim().slice(0, 5000);
  const id = text(body.conversation_id, 100) || crypto.randomUUID();
  // One entry per lesson: saving again in the same conversation replaces that lesson's notes.
  await db.prepare(`INSERT INTO lessons (conversation_id, notes, trouble, created_at) VALUES (?1, ?2, ?3, ?4)
    ON CONFLICT (conversation_id) DO UPDATE SET notes = excluded.notes, trouble = excluded.trouble`).bind(id, notes, trouble, new Date().toISOString()).run();
  return json({ ok: true, status: 'saved' });
}

/* Read-only: what Borges should remember at the start of a lesson. */
async function getMemory(db) {
  const [words, lessons] = await db.batch([
    db.prepare('SELECT spanish, english, misses, sentence FROM words ORDER BY misses DESC, last_missed DESC, id DESC LIMIT 5'),
    db.prepare('SELECT created_at AS date, notes, trouble FROM lessons ORDER BY created_at DESC LIMIT 1'),
  ]);
  return json({ most_missed_words: words.results, last_lesson: lessons.results[0] || null });
}

export default {
  async fetch(request, env) {
    const [, area, id, action] = new URL(request.url).pathname.split('/');
    const get = request.method === 'GET' || request.method === 'HEAD';

    if ((area === 'cards' || area === 'notes') && env.PAGE_ID && id === env.PAGE_ID && get) {
      if (!action) return new Response(area === 'cards' ? page : notesPage, { headers: { ...HEADERS, 'content-type': 'text/html; charset=utf-8' } });
      if (action === 'data') {
        const [words, lessons] = await env.DB.batch([
          env.DB.prepare('SELECT id, spanish, english, sentence, misses, last_missed FROM words ORDER BY last_missed DESC, id DESC'),
          env.DB.prepare('SELECT notes, trouble, created_at FROM lessons ORDER BY created_at DESC'),
        ]);
        return json({ words: words.results, lessons: lessons.results });
      }
    }

    if (area === 'hook' && env.HOOK_ID && id === env.HOOK_ID && request.method === 'GET' && action === 'get_memory') return getMemory(env.DB);

    if (area === 'hook' && env.HOOK_ID && id === env.HOOK_ID && request.method === 'POST') {
      let body;
      try { body = await request.json(); } catch { return json({ ok: false, error: 'Send a JSON body.' }, 400); }
      if (!body || typeof body !== 'object') return json({ ok: false, error: 'Send a JSON object.' }, 400);
      if (action === 'save_word') return saveWord(env.DB, body);
      if (action === 'save_lesson_notes') return saveLesson(env.DB, body);
    }
    return json({ ok: false, error: 'Not found' }, 404);
  },
};
