/* mailbag_rules.h: which folder a message belongs in (30.63.0), as Mailbag decides it: the patterns are worker.js's own (repo mailbag),
   letter for letter, run by a small matcher, so a change there is a line copied here. Mail from a person has no folder. Debt, legal and
   government mail and contact-form leads are never filed, whoever sends them. Only the sender, the subject, Reply-To's domain and
   whether there is an unsubscribe link are looked at; the body is never fetched.
   tools/checks/arm64-mailbag-check.py runs this on the Mac against answers worker.js gave. */
#ifndef MAILBAG_RULES_H
#define MAILBAG_RULES_H
enum { MB_INBOX, MB_RECEIPTS, MB_MONEY, MB_TRAVEL, MB_SCHOOL, MB_DEV, MB_AI, MB_ACCOUNTS, MB_NEWSLETTERS, MB_SOCIAL, MB_PROMOTIONS, MB_JUNK, MB_KINDS };

/* ---- the patterns: letters (either case), . [a-z] [^.] \w \d \b ^ $ ( | ) (?: ) and ? * + {n,m}. Does it match anywhere? ---- */
struct mb_k { const char *p, *e; const struct mb_k *up; const char *a, *b, *from; int min, max; };   /* what is still to match: the pattern from p, and before it, with a set, more of a..b */
static int mb_steps; static const char *mb_start;
static int mb_low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int mb_word(int c) { c = mb_low(c); return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }
static const char *mb_atom(const char *p, const char *e) {   /* just after the atom at p */
    if (*p == '\\') return p + 2;
    if (*p == '[') { for (p++; p < e && *p != ']'; p++) if (*p == '\\') p++; return p + 1; }
    if (*p == '(') { int deep = 0; for (; p < e; p++) { if (*p == '\\') p++; else if (*p == '[') p = mb_atom(p, e) - 1; else if (*p == '(') deep++; else if (*p == ')' && !--deep) return p + 1; } return e; }
    return p + 1;
}
static int mb_one(const char *a, int c) {   /* the one-letter atom at a against c */
    if (!c) return 0;
    if (*a == '\\') return a[1] == 'w' ? mb_word(c) : a[1] == 'd' ? c >= '0' && c <= '9' : a[1] == c;
    if (*a == '.') return 1;
    if (*a != '[') return mb_low(*a) == mb_low(c);
    int no = a[1] == '^', hit = 0; c = mb_low(c);
    for (a += 1 + no; *a != ']'; a++) {
        if (*a == '\\') { a++; hit |= *a == 'w' ? mb_word(c) : *a == 'd' ? c >= '0' && c <= '9' : *a == c; }
        else if (a[1] == '-' && a[2] != ']') { hit |= c >= mb_low(*a) && c <= mb_low(a[2]); a += 2; }
        else hit |= mb_low(*a) == c;
    }
    return hit != no;
}
static int mb_seq(const char *p, const char *e, const char *s, const struct mb_k *k);
static int mb_alt(const char *p, const char *e, const char *s, const struct mb_k *k) {
    for (const char *q = p;;) {
        while (q < e && *q != '|') q = mb_atom(q, e);
        if (mb_seq(p, q < e ? q : e, s, k)) return 1;
        if (q >= e) return 0;
        p = ++q;
    }
}
static int mb_rep(const char *a, const char *b, int min, int max, const char *s, const char *p, const char *e, const struct mb_k *k) {
    if (min <= 0 && mb_seq(p, e, s, k)) return 1;
    if (!max) return 0;
    if (*a == '(') { struct mb_k more = {p, e, k, a, b, s, min - 1, max - 1}; int skip = a[1] == '?' ? 3 : 1; return mb_alt(a + skip, b - 1, s, &more); }
    return mb_one(a, *s) && mb_rep(a, b, min - 1, max - 1, s + 1, p, e, k);
}
static int mb_seq(const char *p, const char *e, const char *s, const struct mb_k *k) {
    if (++mb_steps > 60000) return 0;    /* no subject line is worth more: it is then not a match, and the mail stays */
    if (p == e) {
        if (!k) return 1;
        if (k->a) return s == k->from ? mb_seq(k->p, k->e, s, k->up) : mb_rep(k->a, k->b, k->min, k->max, s, k->p, k->e, k->up);
        return mb_seq(k->p, k->e, s, k->up);
    }
    if (*p == '^') return s == mb_start && mb_seq(p + 1, e, s, k);
    if (*p == '$') return !*s && mb_seq(p + 1, e, s, k);
    if (*p == '\\' && p[1] == 'b') return (s > mb_start && mb_word(s[-1])) != mb_word(*s) && mb_seq(p + 2, e, s, k);
    const char *q = mb_atom(p, e); int min = 1, max = 1;
    if (q < e && *q == '?') { min = 0; return mb_rep(p, q, min, max, s, q + 1, e, k); }
    if (q < e && *q == '*') return mb_rep(p, q, 0, 9999, s, q + 1, e, k);
    if (q < e && *q == '+') return mb_rep(p, q, 1, 9999, s, q + 1, e, k);
    if (q < e && *q == '{') {
        const char *r = q + 1; min = 0; while (*r >= '0' && *r <= '9') min = min * 10 + *r++ - '0';
        max = min; if (*r == ',') { r++; max = 0; while (*r >= '0' && *r <= '9') max = max * 10 + *r++ - '0'; }
        return mb_rep(p, q, min, max, s, r + 1, e, k);
    }
    return mb_rep(p, q, 1, 1, s, q, e, k);
}
static int mb_is(const char *re, const char *s) {
    const char *e = re; while (*e) e++;
    mb_start = s; mb_steps = 0;
    for (;; s++) { if (mb_alt(re, e, s, 0)) return 1; if (!*s) return 0; }
}
#define MB_SITE(list) "(?:^|\\.)(?:" list ")$"   /* the end of a domain, so rbc.com.evil.example is not a bank */

/* ---- worker.js's ---- */
static const char RE_URGENCY[] = "\\b(act now|expires? today|verify your account|suspend|limited time|click here|claim now|final notice)\\b";
static const char RE_KNOWN_SERVICES[] = "^(?:[a-z0-9-]+\\.)*(?:apple\\.com|vercel\\.com|sentry\\.io|github\\.com|stripe\\.com|supabase\\.(?:io|com)|cloudflare\\.com)$";
static const char RE_BANKS[] = MB_SITE("rbc\\.com|interac\\.ca|td\\.com|bmo\\.com|cibc\\.com|scotiabank\\.com|tangerine\\.ca|vancity\\.com|wealthsimple\\.com|questrade\\.com|interactivebrokers\\.com|alpaca\\.markets|coinbase\\.com|kraken\\.com|chase\\.com|wise\\.com");
static const char RE_AI_SITES[] = MB_SITE("anthropic\\.com|claude\\.(?:ai|com)|openai\\.com|ollama\\.com|elevenlabs\\.io|moonshot\\.ai|mistral\\.ai|perplexity\\.ai|groq\\.com?|huggingface\\.co|midjourney\\.com");
static const char RE_SCHOOLS[] = MB_SITE("edu|edu\\.[a-z]{2}|ac\\.[a-z]{2}|sd\\d+\\.bc\\.ca|kpu\\.ca|ubc\\.ca|sfu\\.ca|bcit\\.ca|educationplannerbc\\.ca|registerbc\\.ca|schoolcashonline\\.com");
static const char RE_ACCOUNT_WORDS[] = "\\b(security alert|new (?:sign-?in|login|device)|(?:verification|security|login|sign-in) code|password (?:reset|changed|was changed)|reset your password|(?:verify|confirm) your e-?mail|2fa|two-factor|two-step|2-step verification|passkey|your \\w+ password|password change|signed in to your|successful (?:social +)?log-?in|verify your identity|recovery token|google account data|posting ready to renew)\\b";
static const char RE_BILL[] = "\\b(your (?:receipt|invoice|bill)|receipt from|invoice is available|purchase confirmed|payment receipt|subscription is confirmed)\\b";
static const char RE_REPO[] = "\\[[\\w.-]+/[\\w.-]+\\]";
static const char RE_DEV[] = "(?:github|gitlab|vercel|sentry|cloudflare|supabase|netlify|npmjs|circleci|atlassian|linear|appstoreconnect|itunesconnect|developer\\.apple|testflight|twilio|kaggle|apify|getgitguardian|snaptrade|passiv|insideapple\\.apple|plaid|oeis|producthunt)\\.";
static const char RE_DEV_WORDS[] = "\\b(build (?:failed|succeeded)|deploy(?:ment)?|pull request|workflow run|app store connect|testflight|your [^.]{1,60} submission|uploaded build|available to test|invited you to test|webhook|apple developer)\\b";
static const char RE_RECEIPT[] = "\\b(receipts?|invoices?|your order|order confirmation|payment|statement|billing|renewal|charged|bill is ready|order$|order (?:has been )?(?:received|confirmed|shipped))\\b";
static const char RE_PAYMENTS[] = "(?:stripe|paypal|square|squareup|shopify|venmo)\\.";
static const char RE_TRAVEL[] = "\\b(flights?|boarding pass|itinerary|booking confirmation|reservation|hotel|check-in)\\b";
static const char RE_TRAVEL_SITES[] = "(?:airbnb|expedia|booking|aircanada|westjet|kayak|tripadvisor|airlines?)\\.";
static const char RE_SOCIAL[] = "(?:^|\\.)x\\.com\\.$|(?:linkedin|facebookmail|twitter|instagram|reddit|redditmail|discord|pinterest|tiktok|snapchat|nextdoor|twitch)\\.";
static const char RE_PROMO_WORDS[] = "\\b(sale|\\d+% off|deals?|offers?|coupon|discount|free shipping|limited time)\\b";
static const char RE_LETTER_SITES[] = "(?:substack|medium|beehiiv|gumroad|mailchimp|convertkit|buttondown)\\.";
static const char RE_LETTER_WORDS[] = "\\b(newsletter|digest|weekly|monthly|issue #?\\d+)\\b";
static const char RE_NEEDS_YOU[] = "\\bcollections?\\b|\\bdebt\\b|\\boverdue\\b|\\bpast[- ]due\\b|\\bcourt\\b|\\bsummons\\b|\\blegal notice\\b|\\bfinal demand\\b";
static const char RE_GOVERNMENT[] = "@(?:[\\w-]+\\.)*(?:gc\\.ca|canada\\.ca|gov(?:\\.[a-z]{2}){0,2})\\s*(?:>|$)";
static const char RE_LEAD[] = "\\b(?:form (?:submission|entry)|contact form|new submission from|new (?:customer )?(?:enquiry|inquiry|lead|customer message)|(?:website|web) (?:enquiry|inquiry|lead)|(?:quote|estimate) request|request for (?:a )?(?:free )?(?:quote|estimate)|new message (?:from|via) your (?:web)?site)\\b";
static const char RE_AUTOMATED_LOCAL[] = "(?:^|[._+-])(?:info|hello|hi|news|updates?|support|help|team|orders?|receipts?|invoices?|statements?|sales|marketing|bounces?|admin|security|accounts?|service|contact|robot|automated|system|digest|feedback|alerts?|notify|welcome|rewards|membership|admissions|registrar|orientation)(?:$|[._+-])|no[._-]?reply|do[._-]?not[._-]?reply|notification|newsletter|billing|mailer";

/* the domain after the @ in s, small letters, "" when there is none */
static void mb_domain(const char *s, char *d, int cap) {
    int n = 0; while (*s && *s != '@') s++;
    if (*s) for (s++; *s && *s != ' ' && *s != '>' && n < cap - 2; s++) d[n++] = (char)mb_low(*s);
    d[n] = 0;
}
static int mb_has(const char *s, const char *w) { for (; *s; s++) { int k = 0; while (w[k] && mb_low(s[k]) == mb_low(w[k])) k++; if (!w[k]) return 1; } return 0; }
struct mb_mail { const char *from, *subject, *reply; int unsub; };   /* from as the header has it; reply: Reply-To's domain or address, "" for none; unsub: there is a List-Unsubscribe */

static int mb_lead(const char *subj) { return mb_is(RE_LEAD, subj) && !mb_is(RE_REPO, subj); }
static int mb_asks(const struct mb_mail *m) {   /* it asks something of a person: it is left where it is */
    return mb_is(RE_NEEDS_YOU, m->from) || mb_is(RE_NEEDS_YOU, m->subject) || mb_is(RE_GOVERNMENT, m->from) || mb_lead(m->subject);
}
static int mb_machine(const struct mb_mail *m, const char *host, const char *dot) {
    if (m->unsub) return 1;
    char who[100]; int n = 0, dots = 0; const char *f = m->from, *a = f; while (*a && *a != '<') a++;
    if (*a) f = a + 1; while (*f == ' ') f++;
    while (*f && *f != '@' && *f != '>' && n < 99) who[n++] = *f++;
    who[n] = 0; if (mb_is(RE_AUTOMATED_LOCAL, who)) return 1;
    for (const char *h = host; *h; h++) dots += *h == '.';
    return mb_is(RE_KNOWN_SERVICES, host) || (dots > 1 && (mb_is(RE_BANKS, host) || mb_is(RE_AI_SITES, host)))
        || mb_is(RE_DEV, dot) || mb_is(RE_PAYMENTS, dot) || mb_is(RE_TRAVEL_SITES, dot) || mb_is(RE_SOCIAL, dot) || mb_is(RE_LETTER_SITES, dot);
}
static int mb_scam(const struct mb_mail *m, const char *host) {
    char name[80], first[80], other[128]; int n = 0, k = 0; const char *f = m->from;
    if (*f == '"') f++;
    while (*f && *f != '"' && *f != '<' && n < 79) name[n++] = *f++;
    if (*f == '"') f++; while (*f == ' ') f++;
    if (*f != '<') n = 0;                /* no name in front of an address */
    while (n && name[n - 1] == ' ') n--; name[n] = 0;
    const char *s = name; while (*s == ' ') s++;
    while (s[k] && s[k] != ' ') { first[k] = s[k]; k++; } first[k] = 0;
    int known = mb_is(RE_KNOWN_SERVICES, host), odd = *s && !known && mb_is("paypal|apple|amazon|bank|google|microsoft", s) && !mb_has(host, first);
    int score = odd * 2 + mb_is(RE_URGENCY, m->subject);
    mb_domain(m->reply, other, sizeof other); int i = 0; while (other[i] && other[i] == host[i]) i++;
    if (other[0] && (other[i] || host[i])) score++;
    return score >= 2 && !(m->unsub && !odd) && !(mb_lead(m->subject) && !odd) && !known && !mb_is(RE_BANKS, host);
}
static int mb_sort(const struct mb_mail *m) {
    char host[128], dot[130]; mb_domain(m->from, host, sizeof host);
    int n = 0; while (host[n]) { dot[n] = host[n]; n++; } dot[n] = '.'; dot[n + 1] = 0;
    if (mb_scam(m, host)) return MB_JUNK;
    if (mb_asks(m) || !mb_machine(m, host, dot)) return MB_INBOX;
    int repo = mb_is(RE_REPO, m->subject);
    if (mb_is(RE_SCHOOLS, host)) return MB_SCHOOL;
    if (!repo && mb_is(RE_ACCOUNT_WORDS, m->subject)) return MB_ACCOUNTS;
    if (!repo && mb_is(RE_BILL, m->subject)) return MB_RECEIPTS;
    if (mb_is(RE_AI_SITES, host) || mb_has(m->from, "google-gemini")) return MB_AI;
    if (mb_is(RE_DEV, dot) || mb_is(RE_DEV_WORDS, m->subject)) return MB_DEV;
    if (mb_is(RE_BANKS, host)) return MB_MONEY;
    if (mb_is(RE_PAYMENTS, dot) || mb_is(RE_RECEIPT, m->subject)) return MB_RECEIPTS;
    if (mb_is(RE_TRAVEL_SITES, dot) || mb_is(RE_TRAVEL, m->subject)) return MB_TRAVEL;
    if (mb_is(RE_SOCIAL, dot)) return MB_SOCIAL;
    if (m->unsub && mb_is(RE_PROMO_WORDS, m->subject)) return MB_PROMOTIONS;
    if (mb_is(RE_LETTER_SITES, dot) || mb_is(RE_LETTER_WORDS, m->subject) || m->unsub) return MB_NEWSLETTERS;
    return MB_INBOX;
}
#endif
