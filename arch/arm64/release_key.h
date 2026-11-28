/* CI's release key, public half (13.27.6): release.yml signs each release's kernel8.img with it (the JT_RELEASE_KEY secret,
   tools/release-sign.sh), so a Pi updates straight from GitHub with no step on Joshua's Mac. Trusted for the OS image only,
   never for an app (appsig.c's appsig_os_ok). Written by tools/release-key.sh; all zero means no CI key yet. */
static const unsigned char release_key[65] = { 0 };
