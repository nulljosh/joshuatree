# Joshua Tree Privacy Policy

*Last updated December 8, 2026*

Joshua Tree is an operating system. Your notes, reminders and files stay on your own disk or card. Some features need the internet, and this page says what each one sends.

## What leaves your device
- **Samantha.** Your question and the recent conversation go to her service, turing.jaybulb.com, which runs on Cloudflare. The Pi encrypts them (HTTPS). The PC version doesn't yet, so someone on your network could read them. If she needs to read a file or look something up to answer, that text goes too. The service doesn't save conversations. To answer, it may search Wikipedia or DuckDuckGo for your question. You can point a Pi at a service of your own in `JT/SAMANTHA.TXT`. With her model on the card (Settings, Samantha), a question her service can't be reached for is answered on the Pi and sent to nobody else. Her models are downloaded from GitHub, once, when you press Download.
- **The microphone.** It listens only while you hold Space or run `mic` (`mictest` on a PC). What you say with Space held goes to our service on Cloudflare to be turned into text, and isn't saved. With her hearing on the card (Settings, Samantha, Download) the Pi does that itself and the recording goes nowhere; the text then goes to her as a typed question would. What `mic` and `mictest` hear never leaves your device.
- **Her voice.** The words she says aloud go to ElevenLabs to be spoken. The finished audio is kept for up to a day, so the same line isn't made twice.
- **Weather and the map.** Your rough location comes from your internet address. It is used to fetch the forecast (Stormy, or Open-Meteo when Stormy is down) and, on a PC, a map of your area.
- **Spotify, mail and calendars.** Only if you set them up. Their keys stay on your card and are sent only to sign in. Spotify's pass through Samantha's service, which doesn't save them.
- **Other apps and updates.** Apps such as Stocks fetch what they show, and `update` asks for the newest version.

Like any website, these services see your internet address, and Cloudflare keeps short-term request logs.

## The website
- **The demo.** It is the real system running in your browser tab. What you type stays in the tab, apart from the features above, which go through this site's server. Don't tell the demo's Samantha anything private.
- **Dev kit waitlist.** Your email is kept so we can tell you when Nimbus is for sale. You get one welcome email now and one then. Resend delivers them. Reply "remove" and we take you off.
- **Visits.** Cloudflare Web Analytics counts them without cookies and without following you to other sites.

## What we never do
No ads. No selling data. No tracking cookies.

## Kids
Joshua Tree isn't aimed at children under 13 and doesn't knowingly collect anything from them.

## Contact
Questions: info@jaybulb.com
