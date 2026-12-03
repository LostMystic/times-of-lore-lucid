# Times of Lore Lucid on the web server

Play: https://72.167.37.133/lore/ (public, no login; EverGamer's game page shows it in a frame).

    ./web/build.sh release   # the browser release into build-web-release/web/
    ./web/deploy.sh          # uploads it and swaps it in (refuses a bundle with anything but port.pak and the soundfont)

- Server access: `ssh godaddy` (as fantemp: /data/ai/CCode/games/fantemp/web/SERVER-NOTES.md).
- Files: /var/www/private/lore/ (index.html, exit.html, times-of-lore.js/.wasm/.data, version.json,
  favicons, and .gz copies), root:root, 644/755.
- nginx: /etc/nginx/sites-available/private-sites, a `location /lore/` block before Dragons of
  Flame's: auth_basic off, `Content-Security-Policy: frame-ancestors` 'self', evergamer.com,
  heartbeat.games (and www.), no-cache, gzip_static, .wasm as application/wasm.
- Backup from before (2026-12-03): /root/private-sites.bak-lore-20261203.
- Undo: restore that backup, `sudo /usr/sbin/nginx -t`, `sudo systemctl reload nginx`,
  `sudo rm -rf /var/www/private/lore`.
- Players' game files, saves and settings live in their own browser (IndexedDB), never on the server.
