import fs from "node:fs";
const src = fs.readFileSync("/Users/joshua/Documents/Code/mailbag/worker.js", "utf8");
const a = src.indexOf("const URGENCY"), b = src.indexOf("// The newer folders use a label");
const { scoreMessage, categorize } = new Function(src.slice(a, b) + "; return { scoreMessage, categorize };")();
const senders = ["Ann Lee <ann.lee@gmail.com>", "sam@example.org", "\"Dana\" <dana@acme-doors.ca>", "RBC Royal Bank <alerts@alerts.rbc.com>", "Jo at RBC <jo.smith@rbc.com>", "RBC <info@rbc.com.evil.example>",
 "PayPal Support <help@pay-pal-secure.ru>", "PayPal <service@paypal.com>", "Apple <no_reply@email.apple.com>", "Apple ID <verify@appleid-check.top>", "GitHub <notifications@github.com>", "Vercel <ship@vercel.com>",
 "Anthropic <no-reply@mail.anthropic.com>", "Kim <kim@anthropic.com>", "OpenAI <noreply@tm.openai.com>", "gemini <google-gemini@google.com>", "Prof Hart <hart@ubc.ca>", "KPU Admissions <admissions@kpu.ca>", "School <news@sd36.bc.ca>",
 "Service Canada <donotreply@canada.ca>", "CRA <noreply@cra-arc.gc.ca>", "BC <info@gov.bc.ca>", "Substack <a@substack.com>", "Medium Daily <noreply@medium.com>", "LinkedIn <messages-noreply@linkedin.com>", "X <info@x.com>", "Netflix <x.com.fan@fox.com>",
 "Reddit <u@redditmail.com>", "Airbnb <automated@airbnb.com>", "Air Canada <a@aircanada.com>", "Shop <orders@shop.example>", "Stripe <receipts+acct@stripe.com>", "Store <a@mg.squareup.com>", "Contact Form <wordpress@doors.example>", "Collections <team@agency.example>",
 "billing-team@example.net", "hi.there@example.net", "highland@example.net", "Newsletter <weekly@press.example>", "App Store Connect <no_reply@email.apple.com>", "OEIS <x@oeis.org>", "", "no address here", "Google <a@b", "Bank of Cats <cats@cats.example>"];
const subjects = ["", "Lunch tomorrow?", "Re: your order of the day", "Your receipt from Apple", "Your invoice is available", "Security alert: new sign-in", "Your verification code is 1234", "Reset your password", "Confirm your e-mail", "Successful social  login",
 "[nulljosh/pan] Build failed", "[nulljosh/pan] New submission from a user", "Pull request opened", "Your build of Pan submission was received", "Your " + "x".repeat(61) + " submission", "50% off everything", "Sale ends today, act now", "Final notice: verify your account",
 "Weekly digest", "Issue #42", "Issue 42 is out", "Flight itinerary", "Hotel check-in", "Past due: call us", "past-due", "You owe a debt", "Indebted to you", "Court date", "Courtyard party", "New submission from Dana", "Contact form", "Request for a free quote", "New message via your website",
 "Payment received", "Statement ready", "Order", "Order shipped", "order has been confirmed", "Reorder now", "Deals for you", "An ideal day", "Coupon inside", "Your google password", "2FA is on", "Passkey added", "Expires today", "Monthly newsletter", "TestFlight: ready", "You are suspended", "SUSPEND", "caf\u00e9 menu"];
const replies = ["", "Ann <ann@other.example>", "x@github.com"];
const kinds = ["Inbox", "Receipts", "Money", "Travel", "School", "Dev", "AI", "Accounts", "Newsletters", "Social", "Promotions", "Junk"];
const rows = {}; let n = 0, seen = {};
for (const from of senders) for (const replyTo of replies) for (const u of [0, 1]) {
  let s = ""; for (const subject of subjects) { const listUnsubscribe = u ? "<https://e.example/u>" : ""; const { isJunk } = scoreMessage({ from, replyTo, subject, snippet: "", listUnsubscribe });
    const c = categorize({ from, subject, snippet: "", listUnsubscribe, isJunk }); s += "abcdefghijkl"[kinds.indexOf(c)]; n++; seen[c] = (seen[c] || 0) + 1; }
  (rows[from] ||= []).push(s);
}
fs.writeFileSync("cases.json", JSON.stringify({ about: "What Mailbag's worker.js (repo nulljosh/mailbag) answers for every sender, reply address, unsubscribe link and subject below: a letter a subject, a is Inbox, then its FOLDERS in the order of mailbag_rules.h. All invented.", senders, subjects, replies, rows }, null, 1) + "\n");
console.log(n, JSON.stringify(seen));
