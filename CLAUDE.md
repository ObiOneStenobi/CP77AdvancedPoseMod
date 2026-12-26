# AdvancedPoseMod (Cyberpunk 2077)

Repo GitHub ObiOneStenobi/CP77AdvancedPoseMod, Nexus 35013. Plugin RED4ext in C++ (src/) e script redscript
(scripts/AdvancedPoseMod/). Commit e push li fa l'utente: dopo ogni modifica dare i comandi git con un messaggio che
contenga solo le novità.

All'inizio di ogni sessione leggere STATO.md (obiettivi, decisioni, file toccati, prossimi passi). Approfondimenti
tecnici in docs/RESEARCH.md (sezioni "Game 2.5" e "Vehicles").

## Versioni
- Dalla 1.6.0 tre file con gli stessi script; ogni DLL accetta solo la sua versione del gioco:
  - 2.31 (3.0.80.51928): SDK ad72777, `APM_GAME_231`, RED4ext 1.30, Codeware 1.20
  - 2.5 (3.0.88.46235): SDK 0f5eba4, RED4ext 1.31, Codeware 1.21
  - 2.51 (3.0.88.65183): SDK f9b8e142, `APM_GAME_251`, RED4ext 1.32.3, Codeware 1.22.5+, redscript 0.5.32 (Nexus) o 1.0.6 (solo GitHub)
- Script: redscript 0.5.32. Prove in gioco sulla 2.5 con il profilo Vortex "2.5 APM" (solo mod di base).

## Release
- Zip da dist\ -> release\AdvancedPoseMod-<versione>-game2.5.zip e da dist231\ -> release\AdvancedPoseMod-<versione>-game2.31.zip
  e da dist251\ -> release\AdvancedPoseMod-<versione>-game2.51.zip
  (voci con "/", struttura r6/... e red4ext/...). Prima controllare che script e DLL in dist, dist231 e dist251 coincidano con
  scripts\ e con le build. Changelog per Nexus in release\CHANGELOG-<versione>.md (release\ è gitignored).

## Build (solo in locale, mai in cloud: tools/cloud_build non va usato)
- Il CMake 3.22 di VS 2022 non conosce DOWNLOAD_EXTRACT_TIMESTAMP: usare CMake >= 3.24, per esempio quello di VS 18
  (`C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`).
  Il generatore resta "Visual Studio 17 2022"; serve `%ProgramFiles(x86)%\Microsoft Visual Studio\Installer` nel PATH (vswhere).
- `cmake --preset vs2022` poi `cmake --build --preset release` -> build\RelWithDebInfo\AdvancedPoseMod.dll.
  Se la build fallisce per un SDK vecchio: cancellare build e riconfigurare.
- Build per la 2.51 (stesso codice, SDK f9b8e142, macro APM_GAME_251): `cmake --preset vs2022-251` poi
  `cmake --build --preset release-251` -> build251\RelWithDebInfo\AdvancedPoseMod.dll, da copiare in dist251\.
- Build di test per la 2.31 (stesso codice, SDK ad72777 della 1.3.0, macro APM_GAME_231): `cmake --preset vs2022-231`
  poi `cmake --build --preset release-231` -> build231\RelWithDebInfo\AdvancedPoseMod.dll, da copiare in dist231\
  (copia di dist\ con questa DLL). Si prova sulla 2.31 dal ramo beta Steam `2_31_old` con RED4ext 1.30.x.

## Dopo ogni modifica
- Copiare le tre DLL (build, build231, build251) e gli script in dist\, dist231\ e dist251\
  (red4ext\plugins\AdvancedPoseMod\ e r6\scripts\AdvancedPoseMod\).
- Dopo modifiche ai testi dell'interfaccia: `python tools\gen_loc_template.py`.

## Controllo script senza il gioco (redscript-cli)
- redscript-cli v0.5.32 per Windows (release di https://github.com/jac3km4/redscript) in tools\redscript\ (gitignored).
- `powershell -ExecutionPolicy Bypass -File tools\check_scripts.ps1`: copia gli script della mod e quelli di Codeware
  installati nel gioco in %TEMP%\apm_check, compila contro r6\cache\final.redscripts e stampa solo gli errori nei file
  di AdvancedPoseMod (quelli dentro Codeware sono attesi finché non è aggiornato). Exit 0 = ok, 1 = errori, 2 = manca
  qualcosa; log completo in %TEMP%\apm_check\log.txt.

- redscript 1.0.6 (gioco 2.51) in tools\redscript\1.0\redscript-cli.exe: non accetta `new` per le struct. Il Codeware
  installato (vecchio) dà errori propri: per la verifica completa serve Codeware 1.23.0.

## Strumenti
- WolvenKit.Console 9.1.0 in tools\wolvenkit\ (gitignored): `WolvenKit.CLI.exe archive|unbundle|convert serialize`.
  Legge gli archivi della 2.5. Estrarre sempre in cartelle temporanee fuori dal progetto.

## Cartelle del gioco (sola lettura)
- C:\Program Files (x86)\Steam\steamapps\common\Cyberpunk 2077 (red4ext\logs, r6\cache, r6\logs,
  red4ext\plugins\AdvancedPoseMod\probe, archive\pc\content)
- %LOCALAPPDATA%\REDEngine\ReportQueue (crash dump), %APPDATA%\Vortex\downloads\cyberpunk2077 (zip di altre mod)
- Debug in gioco: config.ini con [Debug] Log=1 e [Probe] DumpRig=1; errori script in r6\logs\redscript_rCURRENT.log.
