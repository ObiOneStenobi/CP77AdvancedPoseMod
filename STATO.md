# STATO – AdvancedPoseMod 1.6.0 in sviluppo (1.5.0 su Nexus)

Aggiornato: 2027-01-02 (riprendere da "Selezione dei gizmo e catene insieme (02/01)" in fondo)

## Obiettivo 1.4.0
1. Supporto gioco 2.5 (3.0.88.46235) oltre alla 2.31 (3.0.80.51928).
2. Fix: il clic su un pulsante vale solo se pressione e rilascio sono sullo stesso pulsante.
3. Talloni (LeftHeel/RightHeel): TOLTI di nuovo il 24/10 (l'osso è il perno che muove l'avampiede).
4. Pose (ed espressioni) lette anche dalle sottocartelle.
5. Marker sovrapposti: il più vicino sopra e cliccabile, quelli dietro più trasparenti (sempre selezionabili).
6. Pose della mano (dita e palmo) salvate, un file per entrambe le mani.
7. Gizmo classici rotazione/spostamento (pulsante a ciclo off/rotazione/spostamento, assi locali con tasto per
   passare a quelli del modello; quando attivi i marker attuali servono solo a selezionare).
8. Studio posa sui veicoli (sulla 2.5).

## Fatto (build ok, script ok su 2.31, copiato in progetto + dist, md5 verificato)
- 2: `m_pressedButtonId` in PoseEditor.reds (azzerato all'update dopo il rilascio).
- 3: BoneCatalog (in coda, `closeUp`), JointLimits `Heel` {-30,30,15,15} da tarare, nativo `APM_GizmoIsPartCloseUp`,
  linea delle dita del piede sempre dal piede, marker kind CloseUp (vicino o selezionato).
- 4: `src/Core/NamedFiles.hpp` (List ricorsivo, Resolve sicuro, nomi UTF-8 "Cartella/Nome"); i salvataggi nuovi
  restano nella cartella principale; rinomina resta nella sua cartella.
- 5: `ResolveMarkerOverlaps` (raggio 12 px, opacità x0.45, ReorderChild solo quando cambia).
- 6: libreria `hands/` (PhotoModeUi.cpp, natives APM_*HandPose*), pulsante "Hands" nell'intestazione delle pose,
  applicata alla mano della scheda aperta; OpenFolder(2).
- 1 (parziale): CheckGameVersion accetta 2.31 e 2.5; MenuGuard cerca `lea rcx,[rdi+0x1xx]` (0x140 nella 2.5).
- Versione 1.4.0 in CMakeLists; translation_template rigenerato.

## Verifica 2.5 (statica, exe/json/bundle in ~/ref231 e ~/ref25 della sessione cloud)
- Hash PhotoModeSystem: tutti presenti nella 2.5.
- Output::Sample: prologo identico (2.5 +0x3AACCC), slot vtable 0x128 invariato.
- gamePhotoModeSystem: PlayerList 0x130, CharacterList 0x180, stride 0x190, SceneSlots 0x1D0, Type 0x5C invariati.
- gameuiPhotoModeMenuController: forward da this+0x140 (era 0x130) -> MenuGuard aggiornato.
- Script: redscript 0.5.31 non legge il bundle 2.5 ("failed to fill whole buffer", flags=2): attendere redscript.
  Nomi delle classi/metodi wrappati presenti nel bundle 2.5.
- Da fare in gioco: contesto anim (ctx+0x48->+0x118), offset struct SDK (Entity::components,
  AnimatedComponent::rig, Rig), ID attributi Photo Mode (15, 74, 28, 56, 68).
- Dipendenze da aggiornare dagli autori: RED4ext, redscript, Codeware (e SDK per la build).

## Fatto dopo (seconda parte)
- Marker sovrapposti: attenuazione graduale solo da vicino (vedi 25/10: < 1,0-1,5 m, 0,5 cm pieno -> 3 cm al 15%).
- Robustezza patch: `src/Game/EngineLayout.*` (offset da RTTI: IComponent.name, AnimatedComponent.rig, Rig.boneNames,
  Rig.tags; components dell'entità verificati/cercati), usato da PhotoModeTracker; Resolve() in OnPostRegisterTypes.
- Gizmo classici: pulsante "Direct/Rotate/Move" accanto a Gizmos, "Local/Global" (pulsante assi);
  anelli 4x32 segmenti (rosso/verde/blu = assi del pannello via nativo `APM_GizmoGetPartAxis`, bianco = vista),
  frecce 3 (hips, oggetti, IK); hit = quadrati invisibili 18 px; drag = spostamento cursore proiettato sulla
  tangente (rad o m); marker solo selezione quando attivo; pref "ClassicGizmo", "ClassicGizmoModelAxes".
- README e RESEARCH.md aggiornati (2.5, veicoli, file mani, sottocartelle, gizmo).
- Il gioco è già alla 2.5: nessun test in gioco possibile finché RED4ext non è aggiornato.

## Fatto il 23/10
- Build con RED4ext.SDK 0f5eba4 (2.5): CBaseFunction/CStackFrame cambiati -> la 1.4.0 accetta SOLO 2.5 (2.31 resta 1.3.0).
  setup.sh e CMakeLists.txt aggiornati; redscript 0.5.32 in setup.sh.
- Script della mod: 0 errori sul bundle 2.5 (errori solo dentro Codeware, non ancora aggiornato per 2.5).
- Pulsante modalità gizmo "Direct / Rotate / Move" accanto a Gizmos; pulsante assi "Local / Global".
- FIX crash/freeze (segnalazioni utenti 1.3.0: freeze toccando un osso; CTD uscendo da Photo Mode dopo molto tempo):
  TargetRegistry teneva lo SRW lock condiviso per tutta la posa (VisitTarget) e i limiti articolari lo riprendevano
  (GetBoneAxes/GetReferencePose) -> deadlock con Set/Clear esclusivo. Ora i lettori usano uno snapshot
  shared_ptr e rilasciano il lock.
- Exe 2.5 ricontrollato il 23/10: invariato (cambiato solo GameServicesSteam.dll).

## Fatto il 23/10 (robustezza, build ok, DLL in dist)
- Genitori: in PhotoModeTracker (costruzione Target) parent >= indice osso -> -1 (radice) + Warn una volta per rig;
  controlli locali in JointLimits, PoseProcessor (occhi, KeepLookAt), GizmoState (catena, punta foglia),
  PoseOverrides (posa neutra), PhotoModeUi (specchio x2), FaceRig, TargetRegistry::GetBoneAxes.
- g_noLookAtCaches protetto da `g_noLookAtMutex` (anche ResetCharacter).
- JointLimits per personaggio: overload con `aCharacter` (LimitLocal, GetReferenceFrame; IK passa il personaggio
  del target, la UI quello selezionato); cache per slot valida per il rig (`TargetRegistry::GetMainRig`), svuotata
  se il rig cambia e con `JointLimits::ResetCache()` ad Activate/Deactivate/uscita. TargetRegistry: GetBoneAxes e
  GetReferencePose con personaggio, ReferencePose.rig.
- Despawn: `EngineLayout::LockAlive` (legge ISerializable::ref +0x08 con SafeMemory, instance == oggetto,
  strongRefs > 0, poi WeakHandle::Lock = IncRefIfNotZero) usato in AddPuppetTargets (entità e componenti, handle
  tenuti per tutta la funzione; entityRef/componentRef presi dagli handle) e ProbePuppet.
- Build: il CMake 3.22 di VS 2022 non conosce DOWNLOAD_EXTRACT_TIMESTAMP -> usare CMake >= 3.24 (quello di VS 18:
  ...\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe 4.2).

## Test in gioco (quando escono RED4ext/Codeware per 2.5)
- Avvio: log red4ext (versione 2.5 accettata, "Layout:" senza Warn inattesi, MenuGuard), redscript_rCURRENT.log
  senza errori della mod; nessun Warn "parent after them".
- Pulsanti: pressione su uno e rilascio su un altro non clicca.
- Pose/espressioni/pose mani (hands/) da sottocartelle; salvataggio nella principale; rinomina resta nella sua cartella.
- Marker sovrapposti (vicino sopra/cliccabile, dietro trasparenti, attenuazione < 1,3 m).
- Pose mani: salva/carica (pulsante Hands), applicata alla mano della scheda aperta.
- Gizmo classici: Direct/Rotate/Move, Local/Global, verso degli anelli, frecce (hips, oggetti, IK), drag.
- Freeze/CTD 1.3.0: trascinare a lungo con IK + limiti; uscire da Photo Mode dopo molto tempo.
- Nuovo: IK + limiti su un personaggio aggiunto (NPC, corporatura diversa) e su V mentre è selezionato l'altro:
  ginocchia/gomiti nel verso giusto; cambiare selezione avanti e indietro.
- Nuovo: aggiungere, sostituire e rimuovere personaggi più volte, uscire/rientrare in Photo Mode (despawn): niente
  crash, target aggiornati.
- Nuovo: "Look at camera" con cambio della posa di Photo Mode (posa ricordata scartata, nessun scatto).
- Da verificare: contesto anim (ctx+0x48->+0x118), offset SDK (Entity::components, AnimatedComponent::rig, Rig),
  ID attributi Photo Mode (15, 74, 28, 56, 68); veicoli (piano in RESEARCH.md).

## Editor espressioni dalle pose del facialsetup (piano approvato in parte, 23/10)
- Ricerca: WolvenKit.Console 9.1.0 in tools\wolvenkit (gitignored), legge gli archivi 2.5. 388 `.facialsetup`
  (`..._rigsetup.facialsetup`, uno per testa) + rig `..._skeleton.rig` (face_rig: 344 ossa, 414 tracce).
  Pose principali FACS: viso 121 (133 con inbetween, es. jaw_mid_open 0.5/1), lingua 18, occhi 12; 255 correttive.
  Dati: mainPosesData.Face.Poses[] {TransformIdx, NumTransforms} + Transforms[] {Rotation, Translation, Bone};
  ordine = bakedData.Face.AllMainPoses[] {Track -> rig.trackNames, NumInbetweens}, pesi inbetween in
  AllMainPosesInbetweens. Delta locali: rotazione di riposo del face_rig = identità, traslazione delta (mm).
- Teste (pwa base vs variante pwa, pma, pma variante, wa, ma): stesse 344 ossa e 121 pose; delta diversi per testa
  (spostamento: mediana 0,2 mm su 1,3 mm, p90 ~1 mm; rotazione: mediana ~1,2° su 4,6°, p90 ~5°). Diff. tra generi
  uguale a quella tra due teste dello stesso genere -> ogni testa è tarata a sé.
- Decisioni: slider = peso posa (0-100%) sommato all'espressione di Photo Mode; togliere i 23 controlli euristici e
  Observe; escludere sguardo, collo, testa; modalità Semplice (~25-30, lista da proporre dopo l'anteprima) /
  Avanzata (tutte); L+R collegati; espressioni salvate: + pesi nel JSON. Niente "parti da neutro" (c'è già
  l'espressione neutra di Photo Mode). Correttive e gizmo osso per osso dopo; rughe non fattibili (materiale).
- Deciso: dati delle teste in file JSON pwa (femminili, e NPC come riserva) e pma (maschili) in
  dist\red4ext\plugins\AdvancedPoseMod\face\; scelta col tipo Photo Mode (1 = F, 2 = M). Obiettivo dopo i test in
  gioco: leggere il facialsetup già caricato per il personaggio (taratura esatta), JSON come riserva.
- Fase A FATTA (23/10): `tools\extract_face_poses.ps1` (WolvenKit unbundle+serialize di
  player_base_heads\player_(female|man)_average\h0_000_p(w|m)a_c__basehead, lavoro in %TEMP%\apm_face o -WorkDir)
  -> `tools\face_poses.py` -> dist\...\face\pwa.json e pma.json (~340 KB, una posa per riga);
  `tools\face_preview.py` -> face_preview.html nella cartella di lavoro (aprirla via http locale, es.
  `python -m http.server`; file:// dal browser della app non va).
  Formato: {version, head, game, bones[nomi], poses[{name, zone, side, mirror, inbetweens[{w, t[[osso,qx,qy,qz,qw,
  tx,ty,tz]]}]}]}, metri. 87 pose: brows 8, eyelids 10, nose 8, lips 35, cheeks 4, jaw 5, ears 2, tongue 15; 257 ossa.
  Inbetween: tra due inbetween (il primo a w=0 è il riposo) slerp rotazione / lerp traslazione; pose sommate per osso
  (rotazioni moltiplicate, traslazioni sommate); locale = riposo*rot, riposo+trasl. Verificato in anteprima
  (jaw_mid_open 31 mm, a 0,5 14 mm; blink solo palpebre).
  Note: lips_together_up/dn, lips_tighten_up/dn, jaw_mid_close, jaw_mid_clench sono VUOTE nelle pose principali
  (agiscono solo via correttive, es. `lips_together_dn__Corr`) -> valutare le correttive singole nella fase B/C.
  tongue_mid_thick scartata (posa di scala). La pwa di head\pwa\ (NPC) ha delta diversi da quella del giocatore.
- Deciso (23/10, dopo la prova in anteprima): NIENTE modalità Semplice/Avanzata, tutte le pose visibili (~55 slider
  con L+R e bipolari). Zone richiudibili (lingua chiusa all'inizio), pose più usate in cima a ogni zona (ordine come
  in tools\face_preview.py ORDER), L+R collegati nascondono le righe R, slider bipolari -100..+100 per le pose opposte
  (BIPOLAR in face_preview.py; nel JSON salvato restano due pesi), "Reset" per zona.
- Fase B approvata (23/10): src/Pose/FacePoses.* sostituisce FaceRig.* (via controlli, Observe, misura); pesi 0-1 (max
  100%) per posa in PoseOverrides (FaceWeights, undo); attributi UI 7800 + indice posa (Last 7999); natives
  APM_FacePose*; espressioni salvate formato 2 {"weights": {nome: peso}}, le vecchie (solo test) non si caricano più.
  NPC (tipo 4) -> pwa. Correttive: DOPO la fase C (regola del peso da ricavare, prima in anteprima), con i 4 slider
  mancanti (lips_together_up/dn, lips_tighten_up/dn).
- Fase B FATTA (23/10, build ok, DLL in dist): src/Pose/FacePoses.* (LoadData in Main, Apply in
  ProcessSecondarySkeleton al posto di FaceRig::Apply, cache ossa per rig+testa, libreria espressioni v2);
  PoseOverrides FaceWeights[128] + faceName (undo); PhotoModeUi Attr::FacePose 7800, Last 7999, g_faceLinked;
  natives APM_FaceAvailable/PoseCount/PoseName/PoseZone/PoseSide/PoseMirror/SetLinked/IsLinked/IsEdited/ResetPose/
  ResetZone/Reset (tolti FaceControl*, FaceResetControl, FaceUnload); Natives.reds aggiornato. FaceRig.* e Observe
  rimossi.
- Fase C FATTA (24/10): redscript-cli 0.5.32 scaricato in tools\redscript; tools\check_scripts.ps1 automatizza il
  controllo (provato anche con un errore voluto); 0 errori nei file della mod (errori solo in Codeware, attesi); script e DLL in dist (md5 verificati). Selettore Body / Face sotto Tools (sezione APM_Mode, sessione
  "FaceMode"); in Face spariscono le sezioni del corpo e c'è la sezione viso: intestazione (espressione caricata, L+R
  pref "FaceLinked", cartella, reset), 8 schede zona (sessione "FaceZone"), righe della zona (LayoutFace le
  riposiziona solo se cambia zona/L+R), "Reset zone" e libreria espressioni sotto. Righe bipolari:
  APM_ValueRow.pairAttribute + RowValue/SetRowValue. Catalogo righe/etichette/chiavi in FacePoseCatalog.reds
  (lips_lower_raise = "Lower lip down", verificato in anteprima). gen_loc_template senza filtro viso: 322 testi.
- Ipotesi da verificare in gioco (RESEARCH.md "Face poses"): scrivere i pesi nelle tracce float del face_rig prima del
  risolutore facciale del gioco -> correttive e taratura per testa automatiche; sostituirebbe solo FacePoses::Apply.
- Fasi: A) tools\extract_face_poses.ps1 + tools\face_poses.py (-> dist\...\face\*.json) + tools\face_preview.py;
  B) src/Pose/FacePoses.* (carica, mappa ossa per nome, Apply al posto di FaceRig::Apply), PoseOverrides, natives;
  C) UI APM_Face (zone, Semplice/Avanzato, L+R), testi + gen_loc_template, APM_FaceFeatureEnabled true;
  D) build, check script, dist, STATO.
- File temporanei della ricerca nello scratchpad della sessione (rigenerabili con gli script della fase A).

## Da fare (ordine proposto)
1. Rilascio 1.4.0: changelog/testo Nexus + lista test in gioco.
2. Editor espressioni (sopra), fase A subito, B-D dopo.
3. Pose adattate all'altezza (opzionale).
- 24/10: RED4ext 1.31.0 (2.5) installato nel gioco. In attesa: Codeware per 2.5 (installato 1.20.5, per 2.31).
  Nel gioco c'è ancora la DLL APM del 17/10 (non la 1.4.0 di dist).
  RED4ext 1.31.0 verificato su GitHub: minimo gioco 2.5, API v1 (la nostra), nessun controllo SDK massimo.
  SDK: dopo il nostro 0f5eba4 c'è 5246e65 (#232, tipi RTTI 2.5): Entity, IComponent, IPlacedComponent,
  ISkinableComponent, AnimatedComponent, Rig, QsTransform invariati -> aggiornamento non necessario.
  Codeware su GitHub: v1.20.6 (19/10) usa ancora l'SDK pre-2.5 (f9ad533); supporto 2.5 solo in PR non ufficiali
  aperte #63 (KelpHect, completa, richiede SDK #227+#228) e #64 (butrico31, rinomina i tipi in conflitto con
  prefisso Codeware). La 2.5 ha nativi CallbackSystem, ScriptableService, KeyInputEvent, AttachController ecc.:
  gli script APM non li usano (grep 24/10), quindi la scelta dei nomi non ci tocca.

- 24/10: build di test 1.4.0 per la 2.31 (APM_GAME_231, preset vs2022-231 / release-231, SDK ad72777): il codice
  compila con entrambi gli SDK (cambiano solo layout, non API; tipi generati usati identici). DLL in dist231\.
  Downgrade: Steam -> Proprietà -> Beta -> `2_31_old` (manifest 8416009761612439010); a mano: depot 1091501
  manifest 3389237510439361019. Sulla 2.31 servono RED4ext 1.30.x e Codeware 1.20.5.

## Fatto il 24/10 (feedback dal test su 2.31; build 2.5 e 2.31 ok, script ok, dist e dist231 aggiornati)
- Reset all azzera anche viso e oggetti in mano (SetHandProp 0 = oggetti della posa); riga Body/Face con "Reset" della
  sola parte (APM_ResetBody = PoseOverrides::ResetAll(true), APM_FaceReset). Tolti gomma e cartella dall'header Face.
- Libreria unica (sezione Pose): Body mode -> schede Corpo | Mani; Face mode -> espressioni (stessa vista, sotto la
  sezione viso). Voci interne in testa ("::t", "::a", "::preset:N": solo Carica): T/A pose e preset mani; tolti i
  pulsanti T/A/Hands dall'header. Tolta la riga dei preset nella scheda mano (i preset sono solo nella lista Mani).
  APM_FaceRename (NamedFiles::Rename condiviso con le pose mani). Tolto il vecchio selettore espressioni.
- Viso: pallino (AddDot/SetDot) sulle schede zona al posto del testo blu (righe senza segno, come nel corpo); 12 righe per pagina
  (APM_FaceRowsPerPage, < n/N > accanto a Reset zone).
- Gizmo: pulsanti icona nella riga Tools (mouse-pointer-2 / move / rotate-3d, box/globe per gli assi, Lucide 1.54.0
  rasterizzate dal browser: stroke 2, 8x8 campioni, opacità per eccesso a quarti = identiche alle esistenti);
  header: titolo largo 286, Pose/Gizmos spostati. Info: tre righe brevi per i gizmo.
- Voci interne della lista con il lucchetto (AddLock, m_poseLocks) al posto di "(built-in)".
- Tasti rapidi (hook di TextEntry, come Ctrl+Z/Y): Ctrl+1/2/3 = Direct/Move/Rotate, Ctrl+4 = assi (PollHotkey 3-6).
- Move: clic+trascina sul marker della parte selezionata = spostamento libero come Direct (m_centerDrag); il marker
  dello sguardo si trascina sempre.
- Rotazione ad anello oltre il limite: RotatePart applica solo la frazione dentro i limiti (bisezione, 10 passi).
- Marker e loro linee: opacità in base alla profondità dietro il più vicino (0-40 cm -> 100-30%, DepthFade), oltre
  all'attenuazione per sovrapposizione (dal 25/10 solo da vicino, vedi sotto).
- Talloni tolti (catalogo, JointLimits Heel, closeUp, APM_GizmoIsPartCloseUp, marker CloseUp). Nota: il tipo CloseUp
  valeva 3 come EyeLook, per questo il rombo non si vedeva.

## Sonda risolutore facciale (24/10, fase 1, da provare sulla 2.31)
- config.ini [Probe] FaceTracks=1 (letto all'avvio): aggancio a animAnimNode_Sermo::Sample (vtable via RTTI, slot
  0x128); durante la chiamata il nodo di input (+0x58) usa una copia della sua vtable con Sample = FaceInput_Sample,
  che logga le tracce float non nulle (nomi da animRig.trackNames, EngineLayout RigView.trackNames) e aggiunge
  FaceTrackWeight alla traccia FaceTrack (ricaricati a ogni apertura di Photo Mode). Log "FaceProbe:".
- Nel gioco: FaceTracks=1, FaceTrack=jaw_mid_open, FaceTrackWeight=0.5. Nei dist: FaceTracks=0.
- Fase 1 OK (log 24/10): tracce con i nomi delle pose, le espressioni di Photo Mode sono valori delle tracce, bocca
  aperta in modo naturale con jaw_mid_open +0.5. Dettagli in RESEARCH.md "Face poses".
- Fase 2 FATTA (24/10, build 2.31/2.5 ok, script ok, nel gioco): hook Sermo sempre attivo ([Face] GameSolver=1,
  riconoscimento: "48 8B 49 58" nei primi 64 byte); FacePoses::ApplyTracks (mappa posa -> traccia per rig, somma
  limitata 0-1 o sostituzione) e FacePoses::Apply (ossa) saltato per le facce passate dal risolutore nell'ultimo
  secondo; pose solo-traccia aggiunte al catalogo (lips_together_up/dn, lips_tighten_up/dn, jaw_mid_close/clench) con
  righe nuove; "From Photo Mode" (APM_FaceCopyGameExpression): copia l'espressione letta dalle tracce e la sostituisce
  (PoseOverrides faceReplace, in undo, salvato come "replace" nel JSON); i reset in quel modo ridanno i valori di
  Photo Mode (FacePoses::ResetWeight). Nel config del gioco FaceTracks=1 solo per il log (peso 0).

## Feedback test fase 2 (25/10)
- Crash all'uscita dal gioco (25/10 00:11, 5 s dopo l'uscita da Photo Mode): Cyberpunk2077.exe+0x2F0892, lettura a 0,
  nessuna funzione della mod nello stack. Se ricapita: provare [Face] GameSolver=0.

## Fatto il 25/10 (build 2.5 e 2.31 ok, script ok, dist, dist231 e gioco aggiornati: DLL 2.31 + script)
- Viso assoluto: FaceWeights con FaceUnset (-1) = posa non toccata (tolto faceReplace, CopyGameExpression, ResetWeight,
  APM_FaceCopyGameExpression / APM_FaceIsReplacing e il pulsante "From Photo Mode"). Risolutore: posa fissata = valore
  nella traccia, le altre restano del gioco. Riserva ossa: somma come prima. Slider = FacePoses::ShownValue (fissata,
  altrimenti GameValue = espressione di Photo Mode letta dalle tracce al primo frame, di nuovo 0,5 s dopo e 0,5 s dopo
  il cambio nel menu, poi ferma). Pallino = IsEdited (fissata e diversa). Reset zone / Reset face = FaceUnset.
  Valori sopra 1 delle mod mostrati (es. 150) finché non si tocca la riga (poi max 100); tracce di controllo NON
  toccate (deciso: niente limite e niente riga Intensità).
- Cambio espressione nel menu (28 per V, 56 per l'NPC scelto con 68): FacePoses::OnExpressionChanged (indice iniziale 0)
  -> PoseOverrides::ResetFaceOf (checkpoint nella cronologia di quel personaggio) e rilettura dell'espressione.
- Espressioni salvate formato 3: tutte le pose (valori assoluti, max 4 al caricamento); la 2 non si carica più.
- Pose senza traccia nel rig: sulle ossa anche quando il risolutore prende il viso (log "Face poses: face rig ... (on
  the bones: ...)"). Testa per le ossa: pma per V maschile e per gli NPC con GetResolvedGenderName = Male
  (PhotoModeTracker::IsMalePuppet, log "added character gender"), altrimenti pwa.
- UI: riga Body/Face a due pulsanti larghi; "Reset body" nell'intestazione nuova della sezione APM_Part (titolo Body,
  sezione 196 alta); "Reset face" nell'intestazione Face al posto di From Photo Mode; numero di pagina 22 px accento.
- Sonda occhi: con [Probe] FaceTracks=1 log "FaceProbe: character N eyes after the solver" (gradi, quando cambiano
  di 0,5°, max 2 al secondo), insieme alle tracce non nulle (eye_*_dir_*) già loggate.

## Test 25/10 mattina (log advancedposemod-2026-10-25-10-45-19) e modifiche dopo
- Sonda occhi: le tracce eye_*_dir_* muovono occhi e palpebre (lineari: 1 = 30° giù, 21° su, 40° di lato; dn 0,5 ->
  15,3°); Guarda la camera usa le stesse tracce. FATTO: lo sguardo del gizmo / occhi verso la camera va nelle tracce
  (FacePoses::SetGaze da ProcessSecondarySkeleton, un frame dopo; EyesEditedByUs), EyelidFollow saltato per quei visi
  (SolverTakesGaze).
- Johnny = personaggio 1 (genere letto "Female": non affidabile, resta pwa); tracce ricevute (lips_l_corner_up 1.00)
  ma viso fermo. FATTO: controllo automatico per viso (OnSolverInput / OnSolverOutput / OnFinalFace: ossa delle pose
  prima e dopo il risolutore e a fine grafo, con una traccia >= 0,2; 30 frame senza risultato -> ossa per quel viso,
  log "the face ignores the facial solver").
- UI: tolti Reset body / Reset face dalle intestazioni (e l'intestazione Body); il cestino resetta la parte aperta
  (Body: posa + oggetti in mano, Face: viso), doppio clic; tolto Reset zone (e APM_FaceResetZone); nelle righe del
  viso il pulsante 0 è un'icona reset (valore di Photo Mode, anche la posa opposta delle righe bipolari); pagine
  < n/N > (sinistra, centro, destra).
- Cambio espressione nel menu: l'undo (solo se c'erano modifiche) ridà il viso intero di prima. Niente messaggi.
- Altri NPC provati: espressioni già funzionanti.

## Test 25/10 pomeriggio (log advancedposemod-2026-10-25-11-21-13): tutto ok
- Sguardo nelle tracce, Johnny sulle ossa, cestino, reset per riga, pagine: funzionano.
- Log: V e NPC "the facial solver poses the face"; Johnny (personaggio 1) ha due componenti viso: due "poses the
  face" e uno "ignores the facial solver (it does not move the face)" -> quello passa alle ossa.

## 25/10/2026: priorità dei marker sovrapposti (ResolveMarkerOverlaps) - da provare in gioco su 2.31 (dist231)
- Causa: copertura con raggio fisso 24 px (da vicino le dita della mano dietro escono dai 24 px dei marker della mano
  davanti -> di nuovo pieni); da lontano molti marker entro 24 px con 3 cm di differenza si attenuavano, e
  behindFade partiva dal marker dello sguardo (0,6 m davanti agli occhi) -> tutto il corpo attenuato.
- Ora: fattore di vicinanza dal marker più vicino (sguardo escluso): pieno < 1,0 m, nullo > 1,5 m; moltiplica
  coverFade e behindFade (da lontano nessuna attenuazione). Raggio di copertura = 3 cm proiettati alla profondità
  del più vicino (minimo 24 px), cerchio; ordine di disegno con metà raggio. Soglie 0,5-3 cm e 40 cm invariate.
- Valori da tarare in gioco (1,0/1,5 m, 3 cm). Le mod richieste per la 2.5 sono uscite: poi aggiornare e provare.
- Prova utente 2.31: funziona; dita della stessa mano troppo nascoste -> raggio 2 cm, attenuazione 1 -> 4 cm.
- Lista viso: 13 righe per pagina (Lips in 2 pagine invece di 3).
- Oggetti in mano nella cronologia (C++: EditState propRight/propLeft, ResetAll li azzera -> Reset Body + annulla li
  rimette in un passo; checkpoint script prima di scegli/svuota/ripristina oggetto).
- Salvataggio posa: se la mano tiene l'oggetto della posa di Photo Mode (prop 0), si salva quello
  (SavePoseWithItems imposta il prop, salva, lo rimette a 0). "Pistol Trumpet.json" (9/10) non ha "props": va
  risalvata. DLL ricompilate (2.5 e 2.31); provato in gioco su 2.31: funziona.
- 25/10: gioco aggiornato alla 2.5 con RED4ext 1.31.0, Codeware 1.21.0, ArchiveXL 1.28.0, TweakXL 1.12.0,
  redscript 0.5.32, CET 1.38.0. DLL 1.4.0 (dist) e script copiati nel gioco; check_scripts sul bundle 2.5: 0 errori
  (anche dentro Codeware). Da fare: primo avvio, lettura log, test in gioco (lista sotto) e veicoli.
- Primo avvio 2.5: crash su ACU (acu_rs.dll non aggiornato, disattivato). Poi errori script: r6\cache\modded era
  della 2.31 (30/08). Il deploy REDmod 2.5 fallisce alla compilazione script con gli script di CDPR stessi
  (tools\redmod\scripts\mods\codeware: "ISerializable must derive from something") appena una mod REDmod ha script
  (FastTravelFromAnywhereToAnyMapPin). Deploy riuscito con -modlist (ordine Vortex, senza quella mod, file senza
  BOM): modded ora 2.5. AdvancedPoseMod 1.4.0 sulla 2.5: hook, layout, AnimGraph, viso, API ok nel log.
- More Occluders disattivata (occluderType sparito nella 2.5): script ok. Crash al caricamento del salvataggio
  (Cyberpunk2077+0x20be897, thread redDispatcher, array con base sporca) anche SENZA AdvancedPoseMod e senza
  tweakdb_ep1.str vecchio (copia in scratchpad della sessione): causa in altre mod. Sospetti: mod che modificano
  settori del mondo (ArchiveXL: Kabuki Diner, Charter Hill Removals, sector count diversi nella 2.5).
- Profilo Vortex "2.5 APM" (solo RED4ext 1.31, Codeware 1.21, TweakXL 1.12, CET 1.38, redscript 0.5.32): il
  salvataggio si carica, AdvancedPoseMod 1.4.0 FUNZIONA sulla 2.5 (log senza errori/avvisi, script ok, Photo Mode,
  rig 71/181/56/344 ossa, viso 93/93 pose e solver, sguardo). Non salvare in quel profilo. Il profilo completo
  resta per la 2.31 (ramo beta, mod 2.31, DLL dist231, deploy REDmod).
- Test dell'utente sulla 2.5: funziona tutto. Veicoli rimandati alla release successiva.
- Release 1.4.0 preparata: release\AdvancedPoseMod-1.4.0.zip (2.5) e AdvancedPoseMod-1.4.0-game2.31.zip (2.31),
  changelog in release\CHANGELOG-1.4.0.md; README (requisiti per versione, build 2.31). Pubblicazione su Nexus e
  GitHub a cura dell'utente.
- Ritorno alla 2.31 per giocare (profilo Vortex completo): RED4ext 1.30, Codeware 1.20.5, ArchiveXL 1.27.4,
  TweakXL 1.11.4, CET 1.37.1, DLL dist231. Deploy REDmod 2.3 riuscito (480 mod, ordine dal load order Vortex,
  servono -rttiSchemaPath=<gioco>\tools\redmod\metadata.json e lancio dalla cartella del gioco, file senza BOM).
- 29/10: requisiti su GitHub: RED4ext 1.31.0 e redscript 0.5.32 invariati; SDK ultimo 5246e65 (già valutato);
  Codeware 1.21.2 (settori/nodi del mondo, eventi widget ink scriptati, inkWidgetLibraryResource: la mod usa solo
  RegisterToCallback vanilla); CET 1.38.1 (solo SDK); ArchiveXL 1.28.6 e TweakXL 1.12.0 non richiesti. Nessuna
  modifica necessaria; README può citare Codeware 1.21.2+.
- 29/10: analisi (piano in attesa di ok): occhi fermi con Guarda in camera = g_gazes non scade (ApplyTracks scrive
  sempre, SetGaze solo se la posa ha modifiche); rischi crash (vtable Sermo 96 voci, subclass finestra TextEntry,
  rig letto dopo despawn, runtime INDEPENDENT, detour senza try/catch) + gestore eccezioni con log; libreria a
  cartelle (ListFolder, Built-in in cima, ←, icone folder/arrow-left; sovrascrittura in sottocartella da
  verificare); veicoli: prima prova in gioco con Log=1/DumpRig=1.
## Fatto il 29/10 (build 2.5 e 2.31 ok, DLL in dist e dist231, NON ancora nel gioco né provate)
- Occhi fermi con Guarda in camera: Gaze.setAt, sguardo ignorato dopo 250 ms senza SetGaze (ApplyTracks e
  SolverTakesGaze); SetGaze solo dal viso con ossa degli occhi (`eyes`, Johnny); log Verbose "gaze from the editor/game".
- CrashGuard (src/Core/CrashGuard.*): DLL bloccata in memoria (PIN), gestore eccezioni vettoriale che scrive
  red4ext\plugins\AdvancedPoseMod\crash.log (modulo+offset, thread, fase) solo se il crash è nel plugin o in una fase
  della mod (Stage), max 8 righe; BeginShutdown all'Unload (i detour passano solo al gioco); Guard = try/catch nei
  detour (Output, input del risolutore, Photo Mode start/end/spawn/update, attributi del menu).
- Sermo: vtable copiata a 256 voci (riserva 96), scambio e ripristino in SampleWithFakeVtable con __try/__finally.
- TextEntry: WindowProc con originale nullo -> DefWindowProcW; Shutdown non azzera più g_originalProc.
- Main: nativi non registrati se la DLL è per l'altra versione del gioco (ScriptLayoutMatchesGame, errore nel log).
- Da provare: sulla 2.31 (dist231) Guarda in camera + modifica + annulla/Reset (occhi seguono); Johnny; uscita dal
  gioco con Photo Mode aperto; DLL 2.5 sulla 2.31 -> errore chiaro, niente crash (redscript segnala i nativi mancanti).
- Libreria a cartelle (script ok, build ok, dist/dist231): la lista mostra una cartella alla volta (m_libraryAll =
  tutti i file, BuildEntries -> "::up" (".." con freccia), "::builtin/" (cartella Built-in in cima, T/A e preset mani),
  sottocartelle "Nome/" con icona folder, poi i file col solo nome); clic su cartella = apre, cartella aperta per
  libreria (m_libraryFolders) e nel titolo ("Poses / Cartella 1/2"). Salva nuovo nella cartella aperta (nativi
  APM_SaveNewPose/APM_SaveNewHandPose/APM_FaceSaveNew con folder, NamedFiles::FreeName); OpenFolder apre la
  sottocartella; rinomina mostra solo il nome. FIX: sovrascrivere una posa del corpo in sottocartella creava
  "Cartella_Nome" nella principale (Save usa NamedFiles::SanitizeInFolder). Icone folder e arrow-left (Lucide,
  rasterizzate con lo stesso metodo: chevron-up identica). Testo nuovo APM-Folder-BuiltIn. 5 righe per pagina;
  niente crea/rinomina/elimina cartella; cartelle vuote non visibili (la lista viene dai file).
- Limite viso sbloccabile (richiesta utenti): lucchetto nell'intestazione Face (face:unlock "lock" / face:lock
  "lock-open" in colore di avviso, pref "FaceUnlocked"): righe fino a 400 (bipolari -400..400, FaceRowMax /
  SetFaceUnlocked), nativo APM_FaceSetUnlocked -> PhotoModeUi g_faceUnlocked (clamp 4 invece di 1). Risolutore: valore
  passato così com'è; ossa (Johnny): oltre l'ultimo inbetween la posa continua allo stesso ritmo (Slerp con t > 1).
  Richiudendo, i valori sopra 100 restano finché non si tocca la riga. Testi APM-Tip-FaceUnlock / FaceLock.
- 30/10 dopo la prova (log advancedposemod-2026-10-30-00-29-09): FIX limite 400% che tornava a 100 al rilascio
  (PoseOverrides::SetFaceWeight tagliava a 1, ora 4). Libreria: pagine in una riga sotto la lista (< n/N >, come il
  viso; posesBody 208, sezione 252); titolo = solo nome + cartella aperta (tolto il nome della posa caricata e la pagina).
- Veicoli, prova 30/10: sessione 1 a piedi (ok). Sessioni 2 e 3 = auto e moto con camera esterna, personaggio
  visibile e animato, ma slot 0 puppet=0: sul veicolo Photo Mode non crea il puppet e mostra il giocatore stesso.
  FATTO: APM_SetPlayerEntity (script, ogni frame con Photo Mode attivo: GetPlayerControlledObject) ->
  PhotoModeTracker g_playerEntity; RefreshTargets, se slot 0 non ha puppet, posa il giocatore come V (se
  IsHumanCharacter); log "no Photo Mode puppet (vehicle): V is the player character itself". Azzerato a Deactivate.
  Da provare: auto e moto, corpo, viso, T pose, IK, marker; uscita da Photo Mode (il giocatore torna normale).
- Prova 30/10 00:51 (sessioni 2-3 su veicolo): il giocatore arriva ma IsHumanCharacter fallisce ("player has no human
  skeleton"). Aggiunto log Info una volta per sessione: classe dell'entità e scheletri (nome(ossa)) -> da riprovare.
- Prova 30/10 01:08: sul veicolo il giocatore è PlayerPuppet con root(152) deformations(183) shadow face_rig(344)
  hair_dangle breasts: IsHumanCharacter voleva root == 71. FATTO: parametro aLargerRig (root >= 71 + ossa richieste)
  solo per il giocatore. NPC aggiunto sul veicolo: comparso lontano (posizione del gioco).
- Espressioni oltre 100: CONFERMATO limite del risolutore (FaceProbe: tracce a 4,00 / 3,41, nessun effetto oltre 1).
  FATTO: FacePoses::Apply per le pose con traccia applica sulle ossa solo la parte oltre l'ultimo inbetween
  (conj(R1)*R(w), T(w)-T1, delta delle teste JSON pwa/pma: approssimati per la testa del personaggio).
- Da provare: veicolo (auto/moto: marker, rotazioni, T pose, viso), espressioni a 200-400% su V, NPC e Johnny.
- Crash utente, precisazione 30/10: NON su veicolo (appartamento, stress test pose, niente oggetti in mano); 0,35 s
  dopo "deactivated", Entity::Detach+0x75 su worker, RBX = entità del personaggio 0 già liberata (primo qword non è
  una vtable). Ipotesi (sua): riferimento forte della mod ultimo proprietario. Verificato: riferimenti bilanciati e
  nessuno tenuto dopo l'uscita; MA RefreshTargets (ApplyPuppetTransforms, thread del gioco) faceva LockAlive di
  entità e di tutti i componenti (161) a ogni chiamata. FATTO: ricostruzione solo se cambia la firma letta senza
  riferimenti (ReadTargetSignature: puppet della lista, giocatore, slot scena, EngineLayout::ComponentsSignature =
  indirizzo+dimensione dell'array componenti, sessione), finché manca la root (rig in caricamento) o ogni 2 s.
- Prova 30/10 (veicoli ok: ossa ed espressioni). Problemi: sul veicolo arriva 15=1 (probabilmente una mod che
  ripristina le impostazioni; il gioco non gira il giocatore) -> la mod girava testa/occhi (KeepLookAt, occhi) e
  bloccava quelle ossa; V animato sul sedile. FATTO: PhotoModeTracker g_playerPosed / IsPlayerPosed (V = giocatore
  sul veicolo) -> LookAtCamera::g_ignored[0] (Reach 0, AimsAtCamera/IsCustom false); AnimGraphHook FreezeAnimation:
  con posa attiva (PoseOverrides::IsEnabled(0)) root/deformations/shadow prendono il fotogramma salvato all'accensione
  (viso, capelli, seno liberi); g_frozen svuotato a ogni attivazione. Log "V is the player in a vehicle ...".
- Prova 30/10: Guarda in camera ok; animazione ferma ma la posa non si vedeva (gizmo sì): deformations/shadow
  prendono le ossa della root nei loro grafi, congelarli nascondeva le modifiche -> ora si congela solo la root.
  Sovrascrivi con conferma al secondo clic come Elimina (m_confirmOverwrite, testo APM-Button-ConfirmOverwrite).
- Prova 30/10: blocco animazione e posa sul veicolo ok. Arma messa in mano sul veicolo restava al giocatore dopo
  Photo Mode (e diventava l'arma del veicolo). FATTO (solo script): PlaceProp sul giocatore (IsPlayer) non toglie mai
  oggetti dal suo inventario, ricorda cosa aveva in ogni mano (NotePlayerHand) e gli oggetti dati (m_playerGivenItems);
  RestorePlayerHands all'uscita (OnTryExitPhotomode / OnExitConfirm, riserva in SyncProps): svuota le mani toccate,
  toglie gli oggetti dati, rimette quelli di prima. Provato: funziona.
- POSE ON ricordato (deciso con l'utente: stessa logica a piedi e sul veicolo): PhotoModeTracker salva Pose on/off di
  V all'uscita (RememberPoseOn in OnExitRequested e Deactivate, pref "PoseOn") e lo rimette all'apertura
  (ActivateSession, PoseOverrides::SetEnabled(0, ...), default acceso). Sul veicolo ferma subito l'animazione; a
  piedi senza modifiche non cambia la posa. Nativo APM_IsPlayerPosed (per ora non usato). Da provare.
- Crash report utente (Desktop\CrashReports, 30/10 02:15): Epic 2.31, DLL 1.4.0 del 25/10, PhotoModeEx 1.4.1,
  RedHotTools; crash 0,6 s dopo l'uscita da Photo Mode su veicolo (Herrera Riptide, MountState Mounted), thread
  redDispatcher, ent::Entity::Detach+0x75, lettura 0xFFFF..., nessun frame di mod (AdvancedCrashReporter). Sul suo
  gioco Photo Mode su veicolo AVEVA il puppet (targets registrati). Simile al crash del 25/10 dopo l'uscita.
- Veicoli: log "PhotoMode: player list slot N puppet=... type=..." (Verbose, quando cambia) e "V has no puppet / no
  animated components" (Info, una volta per sessione); RESEARCH.md "Vehicles" aggiornato. Prova in gioco da fare.
## Guarda in camera: occhi e testa (30-31/10, committato e pushato, provato in gioco: ok)
Gioco installato: 2.31 (3.0.80) -> copiare build231 nel gioco (la DLL 2.5 lo fa crashare all'avvio).
File toccati: src/Pose/PoseProcessor.cpp, src/Game/AnimGraphHook.cpp.
DLL copiate in dist, dist231 e nel gioco. Script invariati.
- Scoperto: la mesh degli occhi (he_*.mesh) è skinnata al face_rig (Head, l/r_J_eye_JNT, pupil, wetness, palpebre).
  Il gioco gira la Head del face_rig per conto suo con Look at camera (30-65 gradi dalla Head della root su una posa
  salvata; posizione uguale, pose di riferimento identiche).
- Fatto:
  - AimFaceRigEyesAtCamera: occhi mirati nel face_rig (dalla sua testa, "avanti" = occhio->pupilla a riposo),
    limiti del gioco 40 lati / 21 su / 30 giù (FaceAxes, KeepInEyeRange). Prova lying: ok.
  - FollowMainNeck: Spine3/Neck/Neck1/Head del face_rig copiano quelli finali della root (g_mainNecks, salvati in
    AimEyesAtCamera) mentre la mod mira alla camera.
  - AnimGraphHook: Look at camera (Fotocamera, Testa/Torace) gestito dalla mod anche senza modifiche (POSE ON).
  - KeepLookAt: limite misurato dal corpo, lati e su/giù separati (ToAngles/FromAngles): Testa 60/35/45 dal petto,
    Torace 120/40/50 dal bacino; petto/bacino ricavati dalla forma (BodyAxes: Spine2->Neck + LeftArm-RightArm,
    Hips->Spine1 + cosce); collo/testa con TurnFaceTo (testa dritta: alto del viso verso l'alto del petto), quote
    Neck 0.35 / Neck1 0.5 / Head 1.
  - Movimento graduale (SmoothLook, molla critica): testa 0.4 s, occhi 0.12 s; reset dopo 0.3 s di pausa.
- Log diagnostici tolti (31/10); FacePoses.cpp torna uguale al commit.
- Collo torto sulla posa del PM pack (31/10, da provare in gioco): BodyAxes era giusto. Causa: sulle pose di Photo
  Mode KeepLookAt partiva dalla testa già girata dal Look at camera del gioco (camera dietro -> ~141 gradi), e la
  rotazione più corta verso il lato opposto (-60) passava dietro il collo (twist -263/114/95). Fix: (A) in
  ProcessMainSkeleton, se RemoveGameLookAt riesce e TakesOverLookAt, le ossa di LookAtChain ripartono dalla posa senza
  il giro del gioco; (B) in KeepLookAt, Neck/Neck1/Head: se la svolta più corta attraversa la schiena, ogni osso fa la
  sua quota passando davanti (max ~160 gradi). Build 2.5 e 2.31 ok, DLL in dist, dist231 e gioco (2.31).
  Da provare: PM pack con camera dietro a destra/sinistra, T-pose, laying_1, posa PM con Look at camera acceso prima
  di sceglierla (lì A non agisce, resta B).
- Limiti dopo il confronto con CDPR (31/10, posa Azione; da provare): Testa su 35 -> 60 (CDPR alza molto di più);
  Torace lati 120 -> 90 (il nostro girava troppo), su 40 -> 65. Giù invariato (45 / 50). Build 2.5 e 2.31 ok,
  DLL in dist, dist231 e gioco.
- Accensione/spegnimento graduale (31/10, da provare; build 2.5 e 2.31 ok, DLL in dist, dist231 e gioco): LookBlend
  per personaggio (peso 0-1 in 0.4 s, smoothstep, reach ricordato durante la dissolvenza). KeepLookAt mescola le ossa
  della catena tra la posa in ingresso e la girata; occhi (AimEyesAtCamera, AimFaceRigEyesAtCamera), FollowMainNeck,
  EyesEditedByUs e i link usano HeadLookShare. AnimGraphHook continua a posare finché ShowsLookAt (anche senza
  modifiche). Warning C4100 aContext sistemato (restano due C4100 'aOut' preesistenti in ScriptApi.cpp 87 e 155).
  Provato: ok. Scatto Torace <-> Testa corretto (31/10, da provare): LookBlend.torso (0-1 in 0.4 s), catena unica
  Spine1..Head con le quote della schiena moltiplicate per torso; limiti dal petto (testa) e dal bacino (torace)
  mescolati per torso, smorzamento sempre nel frame del petto della posa in ingresso.
- Marker degli occhi che balla con Guarda in camera spento (31/10, corretto, da provare; script e DLL in dist,
  dist231 e gioco): incrocio usato solo se le linee convergono (denom > 3e-4, ~1 grado), altrimenti resta l'ultima
  distanza; distanza addolcita (0.2 per frame) in EyeLookPoint (m_eyeLookDistance) e in GetEyeFocus
  (g_shownEyeFocus, riallineato da SetEyeFocus e dal reset). Provato: ok, ma al rilascio il marker si spostava
  (31/10, corretto, da provare): MoveEyeLook salva la distanza del punto trascinato (m_eyeLookDistance) e la fissa
  (m_eyeLookPinned) finché gli occhi non cambiano direzione di oltre ~5 gradi (m_eyeLookPinForward, spazio modello);
  anche il marker del singolo occhio usa quella distanza invece di 0.6 m. Provato: ok.
- Animazione ferma anche a piedi con POSE ON (31/10, da provare; build 2.5 e 2.31 ok, DLL in dist, dist231 e gioco):
  FreezeAnimation (AnimGraphHook.cpp) per ogni personaggio con POSE ON, solo lo scheletro "root" (shadow e
  deformations prendono le sue ossa; viso, capelli, giacca restano animati/fisica). Cambio di posa di Photo Mode
  (PoseGeneration): fotogramma preso dopo 0.6 s (anche all'accensione a piedi; nel veicolo subito). Le ossa del Look at
  camera del gioco (custom: anca, cosce, schiena, collo, testa, occhi; solo occhi: occhi) restano animate.
  POSE ON: V parte acceso la prima volta (preferenza PoseOn, default 1) poi resta com'era; i personaggi aggiunti si
  accendono con la prima modifica o posa caricata. Provato: ok.
- Guarda in camera Torace su pose già girate (Azione di CDPR: middle back girato troppo, 31/10, da provare; build 2.5
  e 2.31 ok, DLL in dist, dist231 e gioco): KeepLookAt riscritto. La schiena gira dal petto (BodyAxes), non dalla
  testa: petto al massimo 45 gradi dal bacino (mai indietro da dove la posa lo ha già), attorno all'asse del bacino,
  quote fisse Spine 0.3 / Spine1 0.25 / Spine2 0.25 / Spine3 0.2, ognuna con JointLimits::LimitLocal (come le
  modifiche; segue il lucchetto dei limiti). Poi testa limitata dal petto girato (60 lati / 60 su / 45 giù) e collo /
  testa come prima. Smorzamento sulla direzione della camera (nel frame del petto della posa) prima dei limiti.
  Provato: ok. Poi (31/10, da provare): con la camera dietro torace e testa scattavano dall'altra parte (la direzione
  rimisurata nel frame del bacino / del petto girato cambiava lato prima): ora i limiti partono dagli stessi angoli
  smorzati (lookSide + lato del petto sul bacino; testa: lookSide - giro reale del petto). SmoothLook con aBehind:
  resta dal suo lato finché la camera non supera di 25 gradi il dietro, poi passa davanti. Giro più lento:
  LookTurnSeconds 0.4 -> 0.6 s (occhi 0.12, accensione / spegnimento e cambio Torace-Testa restano 0.4 s).
  Provato: ok. Poi (31/10, da provare): dal basso CDPR si muove molto di più -> la schiena si piega anche su / giù
  verso la camera (max 15 su / 20 giù dal bacino, attorno all'asse laterale del bacino, stesse quote e limiti),
  testa giù 45 -> 55. Dall'alto il torace girava di lato con la camera davanti (angolo laterale da un offset
  orizzontale minuscolo): lookSide ridotto di cos(pitch) / cos(pitch raggiungibile), quasi zero con la camera
  sopra. Lower back (Spine) ora bloccato nell'editor con Guarda in camera Torace (IsLookAtLockedBone).
  Piedi diversi con POSE ON / OFF: probabile giro di anca e cosce del Look at camera Torace di CDPR (4-10 gradi),
  che la mod toglie; da verificare con Guarda in camera spento.
- Torace rifatto come quello di CDPR (31/10, da provare; build 2.5 e 2.31 ok, DLL in dist, dist231 e gioco). Dati
  dal grafo player_photomode.animgraph e dai preset TweakDB: vedi docs/RESEARCH.md ("How Photo Mode's Look at camera
  is built"). Angoli della camera visti dal personaggio (avanti del modello, in piano), non dal petto (con il petto già
  girato nella posa lo giravamo ancora, anche con la camera davanti). Anca 0.3 lati / 0.2 su-giù con le cosce tenute
  ferme nello spazio modello (gambe e piedi restano); schiena con quote e limiti di CDPR (lati Spine/1/2 0.2, Spine3
  il resto; limiti 7.5/15/15/7.5; su/giù fattori e limiti separati, giù fino a 70 in tutto), peso generale 0.5
  (suppress del preset; anca 4-10 gradi misurati). Lato che svanisce da 60 gradi su/giù. Niente spostamento
  dell'anca di 16 cm. Testa e occhi restano i nostri. Smorzamento del torace: SmoothLook parte 3.
  File di ricerca in %TEMP%\apm_lookat_research (da cancellare a fine lavoro, chiedere all'utente). Causa: EyeLookPoint
  (PoseEditor.reds ~3400) e GetEyeFocus (PhotoModeUi.cpp ~442) lo ricavano ogni frame dall'incrocio delle linee di
  vista degli occhi animati; con occhi quasi paralleli (denom = 1 - b^2 piccolo) l'incrocio salta di molti cm e
  scatta tra incrocio e ripiego (0.6 m / g_eyeFocus) alle soglie 0.15 / 4.0 / 0.05.
- Altri da fare: rendere graduale anche l'accensione/spegnimento di Guarda in camera (ora scatta); controllare se il
  gizmo degli occhi (AimPart / eye edit) ha lo stesso problema della testa del face_rig. (Warning C4100 'aContext'
  già tolto in 8def3f5 con [[maybe_unused]] su ApplyOverrides.)

- Torace solo dalla schiena, assi di CDPR (31/10, da provare; build 2.5 e 2.31 ok, DLL in dist, dist231 e gioco 2.31).
  Deciso con l'utente: anca e gambe fuori dal Guarda in camera (restano della posa e modificabili). Gli assi di CDPR
  sono quelli del personaggio (catena pla_*_off su pla_trajectory), non quelli dell'anca in posa: KeepLookAt gira
  Spine..Spine3 attorno alla verticale e all'asse laterale in piano, accumulati lungo la catena (con la posa
  accovacciata/piegata gli assi dell'anca storcevano il busto, Flex Down). Anca (0.3 / 0.2) tolta: Spine3 prende il
  resto del laterale entro 7.5. Fix POSE ON con camera bassa: il fotogramma congelato teneva anca abbassata e
  ginocchia piegate dall'IK del gioco; RemoveGameLookAt ora ricorda e rimette trasformazioni intere (anche posizione
  dell'anca) di LookAtChain + LeftLeg/RightLeg/LeftFoot/RightFoot. IsGameLookAtBone (Guarda in camera custom): anche
  ginocchia e piedi restano animati. Limite: posa di Photo Mode scelta con Guarda in camera già acceso -> nessun
  fotogramma pulito, la svolta del gioco resta. Da provare: Flex Down camera bassa/alta, POSE OFF/ON con camera bassa,
  piedi uguali con POSE ON/OFF, pose in piedi (Azione), custom.
- Fotogramma pulito anche con Guarda in camera già acceso (31/10, da provare; build 2.5 e 2.31 ok, DLL in dist,
  dist231 e gioco 2.31). Se manca la posa senza la svolta del gioco (RemoveGameLookAt: cache non valida, Torace/Testa
  su camera) -> LookAtCamera::g_wantsCleanFrame; PhotoModeMenuGuard::UpdateGameLookAt (da APM_SetCameraModel, thread
  del gioco) manda al gioco 15 = 0 (NPC: 68, 58 = 0, 68 di nuovo) con g_origForward (stato della mod invariato);
  dopo 1 s (GameLookAtFadeMs; ricomincia se cambia la posa) la cache e il fotogramma congelato (FreezeAnimation non
  congela prima) si prendono, poi rimanda 15/74 (58/78) come li ha la mod; massimo 3 s. ForgetMenu all'uscita.
  Log Verbose "game's Look at camera off for a moment" / "back on". Da provare: cambio posa con Guarda in camera
  Torace e Testa acceso, apertura di Photo Mode con Guarda in camera già acceso, personaggio aggiunto (la pagina NPC
  non deve cambiare selezione), se 1 s basta (svolta residua nella posa).
  Prova 31/10: il personaggio non arrivava nella posa prima della riaccensione. Log: con 15 = 0 il menu rimanda
  74 = 1 (Testa) dopo ~60 ms -> la mod passava a Testa per quel secondo (torace che sparisce e torna). FATTO: 74/78 dal
  menu ignorati mentre la svolta del gioco è spenta da noi; attesa = ossa ferme (WatchPoseSettling: < 15 gradi/s per
  0,25 s, minimo 1 s, massimo 5 s; GameLookAtOffMaxMs 6 s); FreezeAnimation non tiene il corpo fermo nell'attesa.
  Log "back on after N ms (pose remembered, held still / still moving / timeout)". Build ok, DLL in dist, dist231 e
  gioco (2.31).

- Libreria delle pose aperta di default all'avvio del gioco (PoseEditor.reds, pref di sessione "PosesOpen" 1.0;
  poi resta come la lascia l'utente). Script ok, dist e dist231 aggiornati.

- 31/10 pomeriggio: provato tutto sulla 2.31 (dist231): ok (log 15-34-00, nessun crash; "back on after 1030 ms, held
  still"). Crash delle 15:31 non della mod: Tony Casual Store V3.7 + V4.3 installati insieme (@addMethod doppio).
  Libreria aperta di default NON ancora nel gioco (script del 30/10).
- 31/10: DLL 2.5 e script di dist copiati nel gioco per la prova sulla 2.5 (config.ini del gioco lasciato com'è).
  Primo avvio 2.5: r6\cache\modded è il deploy REDmod (mods\, es. Load Begone) del 25/10 per la 2.31; redscript
  compilava contro il suo final.redscripts -> errori Codeware. Rinominata in modded.old. A ogni cambio di versione del
  gioco serve un nuovo deploy REDmod (Vortex lo rifà, la 2.31 lo ha rifatto il 31/10 21:17), non rinominare.

- 31/10: prova sulla 2.5 ok. 1.5.0: versione in CMake, warning C4100 in ScriptApi.cpp (CharacterSelect,
  OnPhotoModeExit) tolti, build 2.5 e 2.31 senza warning, DLL in dist e dist231; template traduzioni invariato;
  check_scripts ok; README aggiornato; release\CHANGELOG-1.5.0.md e zip 1.5.0 / 1.5.0-game2.31. Nel gioco: DLL e
  script di dist231 (per tornare alla 2.31). DLL 1.5.0 non provate in gioco (cambiano solo versione e warning).

## 10/11: segnalazioni utenti (analisi e prove sulla 2.31)
- Crash "NPCPuppet (destroyed)" su redDispatcher (2.5): sospetti UpdateGameLookAt senza controllo di Photo Mode attivo
  (invio di 15/74 e 68/58/78/68 visto nel log anche dopo "Exit requested"), LockAlive nella ricostruzione dei target,
  oggetti in mano ai personaggi aggiunti non tolti all'uscita. Log script aggiunti (Items: character N ..., Exit (...):
  character N holds ...). Prova 10/11: 9 uscite, 4 con oggetti in mano agli NPC, nessun crash. Correzioni da fare.
- Occhi: con Look at camera solo occhi tracce uguali al gioco; con la testa la mod gira gli occhi molto di più (CDPR li
  limita). DECISO dall'utente: va bene così, gli occhi seguono la camera indipendentemente dalla testa.
- Idee: lista oggetti da estendere (Con_Drink ecc., nome del record come riserva, log degli scartati); armi nella mano
  sinistra (2.5: armi a due mani contemporanee, provare WeaponLeft per le pistole); capelli (prova fisica prima); mani
  unite (IK sinistra che segue la destra).

- Segnalazione utente: viso non modificabile con V sul veicolo (slider si muovono, viso fermo); a piedi ok. Sulla 2.31
  provato dall'utente: funziona. Da provare sulla 2.5 (log: "Face poses: ... the facial solver poses the face /
  ignores the facial solver", "V is the player in a vehicle", FaceProbe con FaceTracks=1).
- Armi nella mano sinistra: prima prove sulla 2.31 (blocco tolto + log dello slot), annotarle, poi 2.5.

## Piano 1.6.0 (approvato 10/11)
Ordine: 1 crash, 2 prova armi a sinistra (2.31), 3 lista oggetti, 4 oggetti delle mod, 5 mani unite, 6 rilascio.
Dopo ogni gruppo: build 2.31 e 2.5, check_scripts, dist/dist231/gioco, STATO.
1. Crash: (a) PhotoModeMenuGuard: UpdateGameLookAt/SendGameLookAt fermi se !PhotoModeTracker::IsActive(), salta
   personaggi aggiunti assenti, nuovo PhotoModeMenuGuard::OnExitRequested (ResetCleanFrame di tutti + ForgetMenu) da
   PhotoModeTracker::OnExitRequested e Detour_Deactivate, g_menuCallback/g_menuApply atomici. (b) EngineLayout::BorrowWeak
   (solo riferimento debole) in AddPuppetTargets, ProbePuppet, giocatore sul veicolo; IsMalePuppet col puntatore diretto.
   (c) Script: all'uscita togliere gli oggetti messi dalla mod ai personaggi 1-3 (PlaceProp con puppet come parametro),
   PRIMA di APM_OnPhotoModeExit; se c'erano oggetti, uscita del gioco ritardata di 0,3 s (con e senza conferma).
2. Armi a sinistra: config [Items] LeftHandWeapons=auto|0|1 (auto: 2.5 sì, 2.31 no) + nativo; in prova tutte le armi;
   log AddItemToSlot e slot subito/3 s dopo; messaggio "non si può tenere nella mano sinistra" senza m_noModelItems;
   pose con arma a sinistra e opzione spenta: non messa + messaggio.
3. Lista oggetti: Con_Drink NON esiste (bevande = Con_Edible). Aggiungere Con_Inhaler, Con_Injector (cat. 2), Gen_Misc,
   Gen_Readable, Gen_Keycard, Gen_Tarot, Gen_CraftingMaterial, Con_Skillbook (cat. 3), Gad_Grenade (cat. 1, prova);
   nome di riserva FriendlyName poi EntityName; log Verbose degli scartati con modello (tipo, nome, motivo); dedup con
   ricerca binaria.
4. Oggetti delle mod: src/Game/VanillaRecords.* legge gli ID dei record da r6\cache\tweakdb.bin + tweakdb_ep1.bin (mai
   modded; formato da verificare con uno script) alla prima apertura della lista; nativi APM_PropRecordIsMod /
   APM_ModRecordsAvailable. Oggetti delle mod nella loro categoria e in Tutti con un'icona (Lucide "puzzle") + scheda
   "Mods" come filtro (lista 476 px); regole larghe per i tipi delle mod.
5. Mani unite: quarta opzione del pin IK di ogni mano "Hand" (segue l'altra mano o WeaponRight/WeaponLeft se c'è un
   oggetto), offset preso all'attivazione; solo una mano su Hand; Off/World/Body scollega senza scatti; braccio guida
   prima, poi quello che segue (dopo SolveIkChains, ComputeModelPose fresco); rotazioni del polso (cEdit) restano;
   specchio escluso; in cronologia e nel salvataggio (campo handLink); azzerato da Reset body / T-A pose.
6. Rilascio 1.6.0: CMake, README, changelog, zip.

FATTO 10/11 (build 2.5 e 2.31 ok, script ok, dist/dist231/gioco 2.31; NON provato in gioco):
- 1a: PhotoModeMenuGuard (SendGameLookAt -> bool, controlli IsActive / puppet presente; OnExitRequested; atomici).
- 1b: EngineLayout::BorrowWeak / LooksAlive; AddPuppetTargets, ProbePuppet, IsMalePuppet, giocatore sul veicolo.
- 1c: PoseEditor.reds ClearAddedCharacterItems / TakeOutPlacedItem / ExitItemsGone (wref<ItemObject>, attesa finché
  spariscono, max 1 s, log "Exit: items gone after N ms"); OnExitConfirm rimandato (m_apmExitPending/Resume/Data,
  ripreso in APM_UpdatePoseEditor); m_exiting ferma SyncProps.
- 2: Config [Items] LeftHandWeapons (-1 auto), nativo APM_LeftHandWeapons, m_leftWeapons / m_noLeftItems, log slot
  al posizionamento e dopo 3 s, testi APM-Msg-NoLeftHand / APM-Msg-NoLeftWeapons; [Items] in data\config.ini e dist.
- Prova 10/11 sulla 2.31 (log 20-14-03): TUTTE le armi restano nello slot WeaponLeft (anche con un'arma nella destra,
  su V e NPC); uscita: oggetti degli NPC tolti, "items gone after 66 ms", nessun crash; nessun invio del Look at camera
  dopo la conferma. Quindi: opzione LeftHandWeapons, nativo APM_LeftHandWeapons e testo APM-Msg-NoLeftWeapons TOLTI
  (armi sempre ammesse a sinistra, resta m_noLeftItems se un'arma non resta nello slot); all'uscita
  oggetti tolti anche a V quando è il puppet di Photo Mode (non sul veicolo: lì RestorePlayerHands).
- Da provare: arma nella sinistra di V sul veicolo (giocatore vero: inventario, arma del veicolo dopo l'uscita).

## 13/11: passaggio alla 2.5 per le prove
- Gioco 3.0.88.46235 (2.5), profilo Vortex "2.5 APM" deployato (RED4ext 1.31.0, Codeware 1.21.0, TweakXL 1.12.0,
  CET 1.38.0, redscript; le altre mod tolte, cartelle vuote). DLL 2.5 di dist e script copiati nel gioco (md5 ok).
- r6\cache\modded è ancora il deploy REDmod della 2.31 (31/10; nessuna REDmod nel profilo, Vortex non lo rifà): da
  spostare prima di avviare (modded.old esiste già: è quello del 25/10). FATTO 13/11: rinominata in modded.231.
  Tornando alla 2.31 Vortex rifà il deploy REDmod (nuova modded); modded.231 e modded.old si possono cancellare.
- Prova 13/11 sulla 2.5 (log advancedposemod-2026-11-13-00-01-12): prove 1-9 ok secondo l'utente. Log: nessun
  warning/errore, script compilati senza errori, nessun crash.log né crash dump; 4 sessioni, oggetti piazzati in più
  sessioni, veicolo (mani del giocatore ripristinate), NPC 1-3 aggiunti con armi in entrambe le mani, uscite con
  "items gone after 65 ms", viso: "the facial solver poses the face". Correzioni 1.6.0 punti 1-2 provate su 2.31 e 2.5.

## Prove da fare (aggiornato 12/11; nel gioco: 2.31 con DLL dist231 e script attuali, config Log=1 FaceTracks=1)
Sulla 2.31:
1. Veicolo: V in auto/moto, arma nella mano sinistra (e anche nella destra); uscire da Photo Mode: V non deve restare
   con l'arma, l'arma non deve diventare quella del veicolo, nessuna arma in più nell'inventario; provare a guidare e
   sparare dal veicolo. Log: "Items: character 0 (player) ...", "Exit (...)".
2. Uscita con oggetti in mano anche a V a piedi (puppet di Photo Mode): log "Exit: character 0 ... taken out" e
   "Exit: items gone after N ms"; nessun crash. Ripetere con 1-3 NPC con oggetti e con Annulla nella conferma.
3. Look at camera: cambiare la posa di Photo Mode ed uscire subito (entro 1 s): dopo "Exit (confirmed)" nessuna riga
   "game's Look at camera back on" né "Photo Mode attribute 68/58/78".
4. Aggiungere, sostituire e rimuovere NPC più volte, poi uscire (riferimenti deboli: "character N added", niente
   Warn "Layout:"/SafeMemory).
5. Arma nella mano sinistra salvata in una posa, ricaricata, annulla/ripeti, Reset body.
Sulla 2.5 (Steam senza beta, profilo Vortex "2.5 APM", DLL e script di dist):
6. Le stesse prove 1-5.
7. Viso su V nel veicolo (segnalazione utente: slider che non muovono il viso): log "Face poses: ... the facial
   solver poses the face / ignores", "V is the player in a vehicle", FaceProbe.
8. Selettore NPC (segnalazione utente "no selection for the NPC"): aggiungere un NPC dalla pagina NPC di Photo Mode,
   deve comparire la riga "< nome >"; log "PhotoMode: character N added (human, can be posed)".
9. Palpebre a occhi chiusi con Look at camera sulla testa e camera di lato: POSE OFF / POSE ON (se si chiudono solo
   con OFF è lo sguardo della mod, deciso di tenerlo; valutare di ridurlo solo a occhi chiusi).
Prova 12/11 (log 22-57-54, 2.31): oggetti in mano piazzati solo nella sessione 1 (veicolo) e 7 (a piedi), poi più
nulla (nessuna riga "Items:"). Causa: ClearAddedCharacterItems mette m_exiting = true a ogni uscita; lo azzera solo
SyncProps con Photo Mode spento, ma dopo un'uscita confermata OnUpdate non gira più -> m_exiting resta vero e
SyncProps esce subito nelle sessioni seguenti (l'uscita senza conferma della sessione 6 lo aveva azzerato per caso).
Anche m_wasActive resta vero (Retranslate / KeepLayerOnTop(true) solo alla prima apertura). Uscita dal veicolo:
mani del giocatore ripristinate (ok). Prova 3 (uscita entro 1 s) difficile: la conferma del gioco arriva in ritardo;
nel log nessun invio del Look at camera dopo le conferme.
FATTO 12/11 (solo script, check ok, script in dist, dist231 e gioco 2.31): ResetItemsState (ex ramo "Photo Mode spento"
di SyncProps) e OnPhotoModeLeft (ResetItemsState + m_wasActive = false), chiamato dopo APM_OnPhotoModeExit in
OnTryExitPhotomode e OnExitConfirm. Da provare: oggetti in mano in più sessioni di fila (veicolo e a piedi, uscite con
e senza conferma, con oggetti in mano all'uscita), cambio dell'oggetto della posa.
Segnalazione utente: crash all'uscita spariti togliendo "Photomode UI Improvements" (da verificare se sostituisce
metodi di gameuiPhotoModeMenuController che la mod avvolge: OnUpdate, OnTryExitPhotomode, OnExitConfirm).
Analisi PMUI 1.3.0 (installata nel gioco 2.31, 16/10): solo @wrapMethod, nessuno sui nostri metodi d'uscita (unico
salto di wrappedMethod: OnMenuHoverOut con l'overlay sotto il mouse). Sospetti: (1) archivio che sostituisce
player_photomode.animgraph + FaceGraphSwap.reds (callback Codeware Entity/Initialize e Reassemble: cambia b.graph dei
componenti animati dei puppet NPC; PMUI_BodyGraphHooks / PMUI_RuntimeBodyGraphSwap in ModInfo.reds:38-42, true);
(2) LookAtCharacter.reds: LookAtAddEvent/RemoveEvent propri ai puppet, rimozioni in coda fino a 15 frame (i suoi
commenti citano crash quando Photo Mode distrugge un personaggio con una richiesta attiva); (3) plugin
PMUIThermalTarget.dll (detour sui componenti mesh skinnati, sempre attivo). Prova possibile: hook spenti / DLL tolta.
PMUI 1.4.2 (Desktop, per la 2.5, 03/11): la mod base NON ha più anim graph nell'archivio né FaceGraphSwap; sono nel
componente opzionale "Animations" 1.4.2 (stessi 4 grafi + FaceGraphSwap con Entity/Initialize e Reassemble, attivo
con PMUI_BodyGraphHooks / PMUI_RuntimeBodyGraphSwap). LookAtCharacter.reds identico alla 1.3.0 (PMUI_GazeEvents true);
PMUIThermalTarget.dll cambiata (md5 diverso); HologramHairHook (Entity/Reassemble) spento (PMUI_HologramDots false).
Nuovo: npc.xl con molti NPC aggiunti alla lista di Photo Mode.
Da chiedere agli utenti: crash (versione mod/gioco, log con Log=1, momento del crash, oggetti in mano, Look at camera);
palpebre (screenshot, Look at camera spento, mod della testa/viso, slider palpebre).

## 13/11: ritorno alla 2.31 e punto 3 + sonde fisica (build 2.5 e 2.31 ok senza warning, script ok, dist/dist231/gioco 2.31)
- Gioco 3.0.80 (2.31), profilo completo Vortex; deploy REDmod non rifatto da Vortex: le 478 REDmod erano identiche al
  deploy del 31/10 -> r6\cache\modded.231 rinominata di nuovo in modded.
- Punto 3 FATTO (da provare): PropRecords tipo 3 = gamedataGadget_Record + gamedataGrenade_Record (GetRecordsByType dà
  solo il tipo esatto; Grenade : Gadget : Item); ItemCategory: Gad_Grenade (1), Con_Inhaler/Con_Injector (2),
  Gen_Misc/Readable/Keycard/Tarot/CraftingMaterial, Con_Skillbook (3); nome di riserva ItemPickerName (DisplayName ->
  FriendlyName -> EntityName); doppioni con ricerca binaria; con Log=1 "Items: left out <tipo> <record> "<nome>" model
  ...: <motivo>" (solo record con modello) e il conteggio per tipo. Nativo APM_LogEnabled.
- Sonde fisica FATTE (da provare): src/Game/PhysicsProbe.* ([Probe] Physics=1 all'avvio; PhysicsTestBone /
  PhysicsTestAngle a ogni apertura; chiavi in dist e dist231, Physics=0). Log "PhysicsProbe:": classi dei nodi
  animAnimNode_* (tutte) e agganci a quelle con dangle/dyng/physic/cloth/ragdoll/simul/spring/pendul/jiggle/wind/
  dynamic (max 16, Sample distinti): in quale scheletro girano e se dentro l'output del grafo; per personaggio tutti i
  componenti (classe, nome, hash del grafo degli animati) e le catene degli scheletri secondari (attacco, lunghezza,
  punte); per 30 s ogni 0,5 s l'osso più girato di ogni scheletro secondario (pose on/off); osso di prova girato
  attorno a Z locale ogni frame + "incoming N gradi dalla nostra scrittura" (0 = la fisica riparte dal nostro osso).
  AnimGraphHook: NodeVtable, NodeSample, OutputDepth, ComponentFromContext.
- Decisioni 13/11: catene di capelli/vestiti ricavate dalla gerarchia del rig (niente elenchi di nomi); fisica di una
  catena spenta quando la si modifica e riaccesa con il reset (come, dipende dalle sonde); IK sulle catene da valutare
  dopo le sonde. Mani unite: aggancio AUTOMATICO (all'oggetto se la mano guida ne tiene uno, altrimenti alla mano),
  offset aggiornato quando si sposta la mano che segue.
- Prova da fare (2.31): lista oggetti (granate, inalatori, iniettori, oggetti vari; log degli scartati); sonde con
  config del gioco [Probe] Physics=1 (+ PhysicsTestBone/Angle) su V capelli lunghi, cappotto con dangle, Judy, Rogue.

## Prova 13/11 01:00 (log advancedposemod-2026-11-13-00-48-13, 2.31, Physics=1)
- Fisica: 220 classi di nodi; agganciati animAnimNode_RagdollPose, _Dangle, _BlendByMaskDynamic, _RagdollControl
  (SpringDamp = stesso Sample; CriticalSpringDamp non agganciabile). animAnimNode_Dangle gira in OGNI scheletro di
  capelli/vestiti/seno (hair_dangle, breasts, *_dangle, dangle_setup, dangles, AnimatedNNNN, *_graph) DENTRO l'output
  del grafo: la mod vede il risultato della fisica e lo può sovrascrivere. Nessun componente cloth/fisico: i vestiti
  hanno entGarmentSkinnedMeshComponent (deformazione) + scheletri dangle. Catene dyng_* sotto Head (capelli 3-8 ossa,
  4-10 catene), Hips/Spine (cappotto), orecchini 2 punte; giacca di Rogue (Animated2476): ossa jacket_03/04 attaccate a
  Spine/Spine1 separate (gerarchia piatta, 38 "catene"); breasts = 12 ossa singole su Spine3/braccia. Gli NPC aggiunti
  hanno 3 copie di ogni componente dangle.
- Movimento ogni 0,5 s: POSE OFF 0-6 gradi medi; POSE ON 60-90 gradi medi (max ~178) su capelli/orecchini/cinture:
  con la posa accesa le ossa dangle saltano. Da capire se si vede (tremolio) e perché (input della fisica incoerente?).
- Slider fisica vestiti degli NPC: non trovato nel log (nessun attributo cambiato a mano; candidato 82 della pagina NPC,
  sempre 0); non viene da PhotoModeEx, IGPT o PMUI. Da rifare: cambiarlo con il log acceso e annotare l'ora.
- Oggetti: 592 nella lista (prima 461), granate 102 record (88 scartate: nomi uguali). 6 "no model". Le BD si mettono
  (slot occupato) ma sono invisibili: il controllo dopo 3 s non le vede.

- Utente: il movimento forte con POSE ON era lui che girava la camera/posa velocemente (nessun tremolio visto).
  Slider fisica vestiti degli NPC = del gioco (con la fisica spenta la giacca di Rogue resta ferma nel mondo).
- Richiesta utente: poter modificare anche le ossa del seno (scheletro breasts) -> in lista.

## FATTO 13/11 sera (build 2.5 e 2.31 ok senza warning, script ok, testi 323, dist/dist231/gioco 2.31; DA PROVARE)
- Mesh degli oggetti: nativo APM_ItemVisibleMeshes(item) (componenti con proprietà "mesh": mesh != 0, isEnabled,
  chunkMask != 0, visualScale > 0; con Log=1 riga "Items:   <classe> <nome> mesh= enabled= chunks= scale= layers=" per
  ogni componente mesh); CheckPlacedItem (3 s dopo) toglie anche gli oggetti tenuti ma senza mesh visibile. Oggetti
  senza modello ricordati in red4ext\plugins\AdvancedPoseMod\items_without_model.txt (APM_ItemMarkWithoutModel /
  APM_ItemKnownWithoutModel): non compaiono più nella lista (cancellare il file per riaverli).
- Mani unite: pin IK "Hand" (valore 3 di 7711, solo mani; pulsante pin:3, testi APM-Button-PinHand / APM-Tip-PinHand,
  4 pulsanti larghi 135). IkChainSettings: followHand, linkHand, linkRotation (offset = posizione nel frame
  dell'altra mano). Frame = osso WeaponLeft/WeaponRight dell'altra mano (oggetto o punto fisso della mano), o la mano
  se lo slot è a più di 30 cm (linkHand). SolveIkChains: due passate, la mano che segue dopo, con ComputeModelPose
  fresco; rotazione = frame * linkRotation * cEdit. Aggancio (LinkToOtherHand) dalla posa finale; sgancio verso
  World/Body con PinAtCurrentPlace, Off con BakeChainPose; se l'altra mano seguiva questa passa a World dov'è.
  Trascinare la mano che segue aggiorna l'offset (GizmoIkModelToOffset con il frame, limite 1,6 m). Reset della mano
  = sgancio; specchio escluso; JSON "pin":"hand" + "handLink" {rotationQuat, frame}; caricamento: una sola mano.
- Sonde secondo giro: config del gioco PhysicsTestBone=dyng_back_chain_03_03, PhysicsTestAngle=30.

## Prova 19/11 21:32 (2.31, build231)
- BD: tolte dopo 3 s e salvate in items_without_model.txt (nessun componente mesh). Persistenza tra sessioni da provare.
  5 oggetti senza nome nel log ("right hand:  placed"): usare l'ID del record come riserva.
- Sonda capelli: "incoming 30.0" costante -> la fisica non riparte dall'osso scritto (scriviamo dopo il Dangle); ciocca
  girata, nessun tremolio, resto dei capelli con fisica. Osso 03_03 = 3° di 6 della catena centrale.
- Slider fisica vestiti NPC = attributo 67, 0/1 (interruttore). Mani unite: un solo pin "Hand" (deciso).
- Crash utente 1.5.0 su 2.5 (13:26 in CET, 17:48 uscita con NPC adam_smasher.ent di Photomode NPCs Extended): nessun
  frame della mod, stessa firma (chiamata via vtable di oggetto distrutto). Ha PMUI + Animations, ARP 1.10 (SteadyPose).
  L'utente (sviluppatore) ha Photomode NPCs Extended installata come REDmod (mods\) + r6\tweaks\xbaebsae.
- Prossimo: ossa delle catene fisiche (capelli/vestiti/seno), piano proposto 19/11.

## Ossa fisiche (19/11, approvato; C++ fatto, build 2.31/2.5 ok; script in corso; DA PROVARE)
- Target.chainRoots/groups/hasOwnBones (TargetRegistry::Set -> MarkOwnBones): ossa proprie = non nel "root" dello
  stesso personaggio; nel seno solo i nomi con "chest" (SHL/deltoid esclusi). Pose/PhysicsBones.hpp: gruppi
  "APM_group:l_chest"/"r_chest" (osso virtuale, ruota attorno al centro dei membri e sposta, spazio di Spine3).
- PoseProcessor::ApplyPhysicsBones (dopo ApplyForwardOverrides nei secondari): catena con modifiche tenuta ferma
  (copia dei locali al primo frame, per animatedComponent; g_held svuotata in ResetCharacter) salvo keepPhysics sul
  primo osso della catena (BoneOverride.keepPhysics, JSON "physics": true); poi gruppi, poi modifiche dei singoli.
- GizmoState: g_physics (scheletri fisici del personaggio selezionato, una copia per nome, ossa virtuali dei gruppi in
  coda), ricerche per hash con ripiego sugli scheletri fisici; PublishPhysicsAnimated; revisione; tolti dopo 3 s.
- Catalogo: voci fisiche dopo quelle del corpo (gruppo "~Hair"/"~Breasts"/nome componente), RefreshPhysicsEntries
  solo da APM_PhysicsRevision; ikMove (ossa con indice > 1): GizmoMovePart -> MoveChainBone (CCD, salva rotazioni).
  Assi pannello dei gruppi = Spine3. Spostamento fisico max 15 cm. Nativi APM_PhysicsRevision, APM_PartSkeleton,
  APM_PartChain, APM_PartChainIndex, APM_PartKeepsPhysics, APM_PartSetKeepsPhysics.
- Non fatto: specchio delle ossa fisiche.
- Prova 19/11 22:33 + secondo giro (FATTO, build/script ok, copiato; DA PROVARE): scheletri distinti per rig (V aveva
  due hair_dangle: capelli + acconciatura del vestito); Game/MeshBones (CMesh.boneNames delle mesh visibili via
  ResourceLoader::LoadAsync, già caricate) -> nel catalogo solo ossa usate (log "Physics bones: ... used by the visible
  meshes"; se non tutte lette: tutte, riprova ogni 1 s); gruppi del seno attorno a C_top (pivots); posa ferma salvata
  ("physicsHeld" nel JSON, OverrideSnapshot.held/heldGeneration); scheletro sparito -> RemoveBones (stesso
  personaggio); ResetAll(true) tiene le ossa non del root; ResetBones/APM_ResetPhysics(categoria); categorie
  0 capelli ("hair" nel nome) / 1 seno / 2 vestiti; pin catena BoneOverride.pin (1 world modello, 2 body nel frame
  di Hips) risolto ogni frame (SolvePinnedChains, CCD); script: modalità Body/Face + Hair/Breasts/Clothes, Physics
  On/Off, pin Off/World/Body, marker IK gialli, C_top senza marker (al suo posto il gruppo), supporti piccoli.
- Prova 19/11 23:46: gizmo rigenerati ogni 1 s (mesh mai "tutte lette" -> catalogo ricostruito) e filtro mai
  applicato; gruppi del seno MAI comparsi (i nomi virtuali non sono nel name pool: CName(hash).ToString() nullo);
  pin Body saltava (lo scheletro dei capelli ha Root->Head, niente Hips). Corretto 20/11: PhysicsBones::GroupOfVirtual
  (per hash), mesh fallite saltate, attesa max 10 s poi filtro, revisione solo se il catalogo cambia; g_hips per
  personaggio da ProcessMainSkeleton (PublishHips) usato dal pin Body; marker del seno a dimensione normale; pallino
  "modificato" sui 5 pulsanti di modalità. Log 23:46: giacca di Rogue 2 ossa usate su 47.
- 20/11: controllo d'insieme del seno TOLTO (PhysicsBones::Groups vuoto, regola in commento; ossa del seno spostabili
  una per una, tutte con marker). Pin delle catene: solo Body (= nessun pin, la catena segue testa/corpo) e World;
  il pin sui fianchi (2) resta nel codice ma non è offerto. Provato: tutto ok.

## Oggetti delle mod + props di scena (20/11, build 2.31/2.5 ok, script ok, copiato; DA PROVARE)
- Game/VanillaRecords: ID dei record da r6\cache\tweakdb.bin + tweakdb_ep1.bin (magic 0x0BB1DB47, offset record =
  header[5], int32 count + count x {u64 id, u32 tipo}; confronto sui 40 bit bassi). Nativi APM_PropRecordIsMod,
  APM_ModRecordsAvailable. Selettore 476 px, scheda Mods, icona puzzle (Icons.reds), regole larghe per le mod
  (no Clo_/Cyb_/Prt_). Oggetti Quest/HideInUI ora offerti (telefoni Items.cellphone ecc.); esclusi Shard, Braindance,
  Gen_MoneyShard.
- Prova props (.ent): pulsante "Scene prop..." (testo, default int_accessories_001__cellphone.ent), Codeware
  DynamicEntitySystem.CreateEntity (ResRef.FromString, tag APM_SceneProp), ogni update Entity.SetWorldTransform
  sullo slot WeaponRight (nativo APM_GizmoGetPartRotation); log "Props test:". Eliminata all'uscita.
  Elenco possibile: World Builder entSpawner data\spawnables\entity\templates\paths_ent.txt (~21.000) + liste delle mod.
- Nessuna mod installata aggiunge oggetti da tenere in mano (solo vestiti/capelli: ~2.400 record Items.*).
- Provato 20/11: oggetti delle mod ok (19 dalle mod), prova prop ok (cellphone .ent nato in 0,13 s, gameItemObject,
  segue la mano con un leggero ritardo). TextEntry: Begin(text, aPath) per i percorsi; digitazione chiusa da ogni clic.
- Props di scena come funzione (20/11, build ok, script ok, copiato; DA PROVARE): Game/SceneProps (elenchi .txt di
  entSpawner, paths_ent.txt = base, gli altri = pacchetti; ricerca in C++), GizmoState::GetHandSlot per ogni
  personaggio (PublishHands sul root), PoseOverrides sceneRight/sceneLeft (EditState, JSON "sceneProps", reset).
  Script: scheda Scene + "Path...", una prop per mano e personaggio, sincronizzata con lo stato (carica/undo), tolta
  se non nasce in 3 s, entità eliminate all'uscita (stato tenuto).
- Crash 20/11 22:27: scelta la prima voce dell'elenco, ep1\characters\entities\player\player_wa_fpp_ep1.ent (creata
  come PlayerPuppet, crash 0,2 s dopo: lettura a 0xD9). Ora SceneProps::IsAllowed esclude characters\entities\player\
  e i file "player_*" (dall'elenco, da Path... e dalle pose caricate; nativo APM_ScenePropAllowed).

## Elenco Scene nostro, senza NPC + gomma nella ricerca (20/11, build 2.31/2.5 ok, script ok, copiato; DA PROVARE)
- Causa NPC rimasti (es. receptionist): il filtro toglieva solo "characters\" e "player_*", ma molti NPC sono in
  quest\, open_world\vendors\, community\...\npc_instances.
- tools\scene_props_list.ps1 (+ .py): WolvenKit estrae tutti i .ent di content+ep1 (21.565, 23 s), serializza (14.641
  senza characters\, ~2 min), classifica: tolti puppet (NPCPuppet ecc., 180), aspetto da characters\ (133), mesh
  skinnata da characters\ (90), folle istanziate (entInstancedAnimationComponent, 87), rig da characters\ (15).
  -> dist(231)\red4ext\plugins\AdvancedPoseMod\scene_props.txt (12.762 voci, 1 MB; dist è gitignored: si rigenera con
  lo script). Generato dagli archivi 2.31 (gioco installato): voci solo-2.5 mancano.
- SceneProps: prima scene_props.txt, poi le liste dei pacchetti di World Builder (il suo paths_ent.txt solo se manca
  il nostro); scene_props_excluded.txt = template trovati personaggi in gioco (SceneProps::Exclude, nativo
  APM_ScenePropExclude). Script: se l'entità creata è gamePuppet -> eliminata, esclusa, messaggio
  APM-Msg-ScenePropCharacter. Scheda Scene visibile anche senza World Builder (c'è il nostro elenco).
- Path... TOLTO (deciso con l'utente: rischia solo problemi): pulsante, digitazione del percorso, testi; piè di
  pagina del selettore com'era prima (< 100, testo 236, > 100). Nativo C++ APM_TextEntryBeginPath resta (non usato
  dagli script). Le props si scelgono solo dall'elenco (o arrivano dalle pose salvate).
- Crash 20/11 23:17: 3dmap_view.ent (gameuiWorldMapGameObject) in mano -> crash 0,1 s dopo (lettura 0x5D, niente
  nella mod). Classificatore: tolti sistemi di gioco (160: mappa, anteprime UI, camere tranne SurveillanceCamera,
  luce di Photo Mode, dbgSpawner, coperture, NcartStationMarker, componenti RenderToTexture/HolocallCamera) e template
  senza niente da vedere (1.054: niente mesh/particelle/decal/luci/distruzione/cloth né aspetto; es. pezzi d'arma,
  slot del loot). Elenco ora 11.557 voci, copiato in dist, dist231 e gioco.
- Crash 20/11 23:29: q305_av_camera_drone.ent (vehicleBaseObject) in mano -> crash (lettura 0xB5). Tolti tutti i
  veicoli interi (classi vehicle*, 393; i pezzi entEntity sotto vehicles\ restano). Elenco 11.215 voci, copiato.
- Preferiti (FATTO 20/11, build 2.31/2.5 ok, script ok, copiato; DA PROVARE): stellina (pick:starN, icone Lucide
  star / star-filled generate dal poligono, overlay AddIconOverlay) a destra di ogni riga (righe larghe 400);
  scheda Preferiti (categoria 6, icona stella, prima di All; All/Weapons/Food/Other 60, Mods 66); risultati: indice
  oggetto o -(preferito+1) per le props (ResultIsScene/ResultScenePath); ultimi aggiunti in cima. C++ in ScriptApi.cpp
  (favorites.txt: "item <record>" / "scene <percorso>", nativi APM_Favorite*). Testi APM-Tip-Favorites /
  FavoriteStar (359).
- Crash: tutti e tre (player_wa_fpp_ep1 = PlayerPuppet, 3dmap_view = gameuiWorldMapGameObject, q305_av_camera_drone
  = vehicleBaseObject) sono classi con un sistema nativo dietro e crashano 0,1-0,2 s dopo la nascita con lettura a
  indirizzo quasi nullo (0xD9, 0x5D, 0xB5). DECISO: solo classi semplici (PLAIN_TYPES: entEntity, gameObject,
  gameItemObject, gameweaponObject, entGameEntity, gameItemDropObject); tolte 2.291 voci di classi speciali
  (dispositivi, porte, luci, loot...). Elenco 9.176 voci, copiato.
- Linguette del selettore su due righe: stella (40) + All/Weapons/Food/Other (97) a y 44; Mods/Scene (97) a y 76;
  righe da y 112 (prima 80), piè di pagina di conseguenza. Script copiati.
- 23/11: log "placed" con il nome del selettore (ItemPickerName) + record, mai vuoto; ItemPickerName anche per il
  nome nel pannello (ItemName), HeldItemName e i messaggi NoLeftHand/NoModel. Script copiati.
- Specchio ossa fisiche (FATTO 23/11, build 2.31/2.5 ok, DLL in dist, dist231, gioco; DA PROVARE): PhotoModeUi.cpp
  MirrorPhysicsChain (da MirrorGroup per i gruppi "~", da MoveChainBone e SetPartKeepsPhysics). Copia tutta la
  catena dell'osso toccato sulla catena opposta: rotazioni con la ricetta del corpo sulla posa di riferimento dello
  scheletro fisico (GetPhysicsReference via TargetRegistry::ForEach, rig+entità; posizioni di riposo calcolate),
  offset del seno, interruttore fisica. Coppia (PhysicsPartner): nome (left/right, Left/Right, l_/r_, _l/_r, _l_/_r_)
  verificato con la posizione di riposo specchiata entro 3 cm, altrimenti osso proprio alla posizione specchiata
  entro 1 cm; ossa al centro (|x| < 1 cm) senza opposto. Catena senza modifiche (reset) -> ResetBone sull'opposta.
  Pin non specchiati. Ipotesi: spazio modello degli scheletri fisici = quello del corpo (X = sinistra/destra).
- Prova utente 23/11: la catena dei capelli non segue perfettamente. Aggiunta diagnosi (Log=1, max 1/s) "Mirror
  physics:": coppie (nome/posizione), scarto della posa di riposo da un'immagine speculare (cm), scarto della rotazione
  finale dell'osso opposto dallo specchio (gradi, misurato sull'ultimo fotogramma), ossa senza opposto. DLL copiate.
- 23/11 verifica oggetti senza mesh con WolvenKit (factories\items|quest *.csv -> 580 nomi di entità): 305 con mesh
  proprie, 163 solo aspetti, 36 senza niente, 76 non lette. Ma i template condivisi senza mesh (weapon_root,
  blank_weapon, generic_item_drop, cyberware root) servono a moltissimi oggetti che prendono il modello
  dall'aspetto (weapons_appearances.csv, parts_appearances.csv): escluderli per template toglierebbe le armi.
  Conclusione: niente filtro offline, resta il controllo in gioco (3 s, items_without_model.txt).
- Gomma: svuota senza selezionare il campo. Pagina centrata con SetAnchorPoint(0.5, 0) a x 238 (il testo si
  restringe al contenuto, la centratura nel riquadro largo non bastava). Da verificare in gioco.
- Selettore: pagina n/N 22 px accento (come la lista pose); conteggio oggetti tolto (testi APM-Picker-Count /
  SceneCount spariti, template 357 testi).
- Ricerca oggetti: pulsante gomma (pick:clear, icona eraser) tra il campo (ora 352) e la X: svuota e riapre la
  digitazione. Testo APM-Tip-ClearSearch (template 361 testi).

## DA FARE (20/11) - riprendere da qui
Stato: tutto committato (ultimo commit 477530c "Item search: Enter only confirms..."), resta solo STATO.md.
Build 2.31 e 2.5 aggiornate e copiate in dist, dist231 e gioco. Gioco installato:
2.31 (DLL di build231). Provato in gioco sulla 2.31: ossa fisiche, mani unite, oggetti senza mesh, oggetti delle mod,
prova props; le props di scena come funzione completa e gli ultimi ritocchi sono DA PROVARE.

1. Provare in gioco (2.31): scheda Scene (12.837 oggetti senza personaggi, pagine, ricerca, Path...), props in tutte e
   due le mani e sugli NPC aggiunti, salvataggio/caricamento della posa con props, undo/redo, Reset body, uscita e
   rientro da Photo Mode (la posa ricordata ricrea le props), prop che non nasce in 3 s (messaggio); Invio nella
   ricerca oggetti; telefoni (Items.cellphone ecc.) nella lista; BD che non tornano dopo aver riaperto Photo Mode.
2. Provare tutto sulla 2.5 (dist, DLL di build): ossa fisiche, MeshBones (ResourceLoader::LoadAsync), mani unite,
   oggetti delle mod (tweakdb.bin della 2.5), props di scena (Codeware 2.5), e le correzioni dell'uscita da Photo Mode
   con NPC aggiunti (crash segnalati dagli utenti, mai provate sulla 2.5).
3. Piccole cose aperte: nome vuoto di alcuni oggetti nel log (usare l'ID del record); specchio sinistra/destra per le
   ossa fisiche (ciocche left/right, ossa del seno); APM_GizmoGetPartRotation dichiarato ma non più usato; ritardo
   delle props (si aggiornano dagli script: si potrebbe fare dal C++); props: rotazione/offset si regolano solo con
   la parte "hand prop".
4. Prima del rilascio: decidere sulle sonde (PhysicsProbe, FaceTracks: in dist Physics=0) e sul config.ini del gioco
   (Physics=1, FaceTracks=1, PhysicsTestBone vuoto); README (ossa fisiche Hair/Breasts/Clothes, pin catena,
   mani unite, oggetti delle mod e nascosti, props di scena con World Builder, oggetti senza mesh);
   release\CHANGELOG-1.6.0.md; versione 1.6.0 in CMakeLists; zip dist e dist231 (controllare che coincidano con
   scripts\ e le build).
5. Vecchi punti mai segnati come provati (24/10): reset Body/Face/all con oggetti in mano, liste con voci interne,
   rinomina espressioni, pagine viso, icone gizmo, centro in Move, anelli al limite, opacità per profondità.
6. In attesa (scelta dell'utente): pose adattate all'altezza; controllo d'insieme del seno (codice spento in
   PhysicsBones::Groups) e pin catena sui fianchi (2, non offerto).

## Controllo totale (26/12): segnalazioni Nexus + revisione del codice (corretto: vedi la sezione dopo)
Deciso dall'utente: la prossima versione esce in tre file: 2.31, 2.5 e 2.51 (l'utente può installare la 2.51 quando c'è
una build da provare). Patch 2.51 uscita l'8/12 = 3.0.88.65183: RED4ext 1.32.3 (minimo 2.51), SDK f9b8e142, redscript
1.0.6, Codeware 1.22.5 / 1.23.0, CET 1.39.2. PE = PoseEditor.reds. [C] = confermato nel codice, [P] = plausibile.
1. 2.51, crash all'avvio (molti utenti) [C, da provare sulla 2.51]: Main.cpp ScriptLayoutMatchesGame accetta ogni
   versione >= 3.0.88 e registra i nativi; CGlobalFunction::Create cerca l'hash CGlobalFunction_ctor, tolto dall'SDK 2.51
   (tolti anche Memory_Vault_Free, Handle_DecWeakRef, CString_ctor_span...) -> l'SDK mostra un errore e chiude il gioco.
   Fix: nativi solo sulle versioni in elenco; terza build con SDK f9b8e142; PhotoModeMenuGuard.cpp:241
   (CBaseFunction_Handlers -> CScriptNativeFunctionMap_NativeFunctions). Indizio dalla DLL non ufficiale di Cak3exe: sulla
   2.51 la posa di Photo Mode si sceglie solo con POSE OFF -> controllare MenuGuard (cambio posa non visto).
2. Crash all'uscita: ScriptApi.cpp:127, 152, 1583, 1596 `new (aOut) Handle` senza rilasciare il valore di prima [C]; con
   PublishCamera (PE:4785, ogni frame) il componente root di V prende riferimenti in più [P: dipende dalla VM, loggare
   il refcount]; c'è dalla 1.2.0. Fix `*aOut = std::move(handle)`. g_held usato fuori dal lock (PoseProcessor.cpp:1609,
   1866, 2071) [C]. MeshBones g_tokens mai svuotata [C]. Correzioni del 10/11 (Look at camera, BorrowWeak, oggetti) ancora
   da pubblicare. Uninitialize non chiama RestorePlayerHands [P]. APM_OnPhotoModeExit prima di wrappedMethod [P].
3. Palpebre / occhi che scattano: AnimGraphHook.cpp SampleWithFakeVtable, corsa tra thread sul nodo condiviso: chi
   finisce prima rimette la vtable, l'altro viso perde le tracce per un frame [C la corsa, P il legame]. Fix: copia
   installata una volta o contatore per nodo, solo per i nostri personaggi. GazeTimeout 250 ms (FacePoses.cpp:177) [P].
   Palpebre che non si chiudono: L+R salta il secondo occhio se il primo ha già il valore (PhotoModeUi.cpp ~915) [C];
   sguardo in alto o "Widen" che si sommano a Blink [P].
4. Marker più in basso nei formati verticali [C, screenshot e log dell'utente: 1728x2160, canvas 3840x4800]: il gioco
   tiene l'interfaccia 3840x2160 centrata; fix: togliere (Hc - 2160)/2 in ProjectPoint / UnprojectFromScreen, anche
   layer e calibrazione del cursore. Verificare 16:10 (Steam Deck), 32:9.
5. File: posa con JSON di forma inattesa -> eccezione fuori dal try, crash (PoseOverrides.cpp:817) [C]; salvataggi senza
   controllo e con trunc (PoseOverrides.cpp:778, PhotoModeUi.cpp:2483, FacePoses.cpp:932) -> .tmp + rename [C];
   Overwrite di "Nome (1)" o con accenti crea un altro file (Save usa SanitizeInFolder) [C]; Rename senza scrivere cambia
   i nomi con caratteri speciali (PE:3724) [C]; Delete/Overwrite/Reset restano armati nascondendo il pannello (PE:2031) o
   cambiando personaggio [C]; Save new non salva l'oggetto della posa (PE:6475) [C]; testo solo ASCII.
6. Comandi: braccio oltre 90 gradi di lato scatta (JointLimits.cpp:343, side 100 ma asin +-90), anche con IK [C]; dita sul
   bordo del limite non si muovono (PhotoModeUi.cpp ~1107) [C]; un clic senza movimento cancella il redo [C]; rotella
   catturata se il drag si annulla (PE:5902) [C]; Ctrl+Z / tasto destro durante un drag [C]; drag che resta dopo
   Alt+Tab [P]; tasti rapidi premuti in gioco eseguiti all'apertura di Photo Mode [C]; g_keysDown non svuotata [C].
7. Ossa fisiche (solo 1.6.0): `held` non azzerato da reset / undo [C]; modifiche cancellate se lo scheletro non è
   campionato per 3 s (GizmoState.cpp:455, BoneCatalog.cpp:256) [C]; specchio: con fisica accesa copia la posa simulata,
   pin non specchiati [C], catene fermate su fotogrammi diversi per lato [P]; oltre 8 scheletri / 20 ossa non
   selezionabili [C]. Il log "Mirror physics:" non è ancora stato prodotto (DLL delle 23:56 del 23/11 mai avviata).
8. Compatibilità: più di 4 attori (Characters::Count, PMUI + NPC Selector): stato perso quando un puppet cambia slot [C];
   Immersive Third Person: FreezeAnimation riscrive le trasformazioni intere del root, scala compresa [P]; Photo Mode Tools:
   Look at camera della mod ignora il blocco dello sguardo [C] -> opzione "gestito dal gioco"; NPC con root diverso da 71
   ossa scartati senza log [C]; props: un solo m_checkTimer, oggetto escluso per sempre se lo slot è vuoto dopo 3 s [P].
Causa NON trovata: viso fermo nel veicolo, pulsante Pose editor che sparisce, selettore dei personaggi assente (un
utente l'ha risolto togliendo una "Boneware patch mod"): servono log con Log=1.
Già a posto: valore trascinato sopra "0" (1.4.0); nativi 165 / 165 coerenti; dist, dist231 e gioco uguali alle build.

## Correzioni del controllo totale (26/12): punti 1-8 fatti, NIENTE ancora provato in gioco
Commit e push li ha fatti Claude (autorizzato per questo lavoro). Tre build senza errori, script ok (redscript 0.5.32).
1. 2.51: terza build (preset vs2022-251, build251, dist251). Versione sconosciuta: nativi non registrati, il gioco parte.
2. Uscita: handle assegnati e non ricostruiti (ReturnHandle), catene ferme condivise (shared_ptr), mesh lasciate a
   fine Photo Mode.
3. Palpebre: nodo Sermo condiviso con contatore; scadenza dello sguardo 1000 ms; L+R imposta anche il lato diverso.
4. Marker su schermi più stretti di 16:9: APM_ScreenTop() = (altezza canvas - 2160) / 2, layer dei gizmo spostato in su.
5. File: NamedFiles::Write (.tmp + rename), lettura senza eccezioni, nomi UTF-8, Save new salva gli oggetti, conferme
   annullate al cambio di pannello / personaggio / selezione, Overwrite dice se il salvataggio non riesce.
6. Comandi: braccio con limiti swing-twist (src/Math/SwingTwist.hpp), dita che scorrono lungo il limite, il ripeti si
   perde solo se lo stato cambia, drag chiusi dopo Alt+Tab, tasti rapidi solo in Photo Mode.
7. Ossa fisiche: modifiche tenute se lo scheletro c'è ma non è campionato (TargetRegistry::HasBone); specchio con i pin
   e, con la fisica accesa, della sola modifica; 16 scheletri / 40 ossa.
8. Compatibilità: scala delle ossa lasciata viva con l'animazione ferma; config.ini [Compatibility] GameLookAt=1 lascia
   Look at camera al gioco (scelto il config.ini, non un pulsante: nessun testo nuovo); NPC accettati con ogni "root" di
   almeno 71 ossa che ha quelle umane, altrimenti il log dice perché no; oggetti controllati per mano.
Restano: più di 4 attori (dopo la 1.6.0); viso fermo nel veicolo, pulsante che sparisce, selettore assente (servono log).

### Da provare in gioco
- 2.51 (dist251): il gioco parte, il pannello si apre, una posa si applica; cambio della posa di Photo Mode con Pose ON.
- 2.31 e 2.5: uscita da Photo Mode con NPC aggiunti, più volte; dopo molto tempo; con capelli / vestiti modificati.
- Palpebre con 2-4 personaggi; finestra 16:10 o verticale: marker sulle ossa, trascinamento, occhi.
- Braccio oltre 90 gradi con i limiti; pose con accenti e "(1)"; annulla / ripeti; Alt+Tab durante un trascinamento.
- Specchio delle ossa fisiche con pin e con fisica accesa (Log=1: righe "Mirror physics:").
- GameLookAt=1 con Photo Mode Tools; Immersive Third Person con la posa attiva.
Verifica script per la 2.51 non completa: serve Codeware 1.23.0 (2,7 MB, da approvare).

## Oggetti che possono far crashare (26/12): FATTO, da provare in gioco
Causa dei tre crash del 20/11 (dump aperti con cdb): stesso difetto. Funzioni che leggono un campo di un record TweakDB
(+0x33FC7C, +0x33FE0C, +0x33F1A8, chiamano game::data::GetTweakDB +0x33FF64) su un record nullo: una prop nasce dal solo
template, senza record, e PlayerPuppet / mappa / veicoli lo leggono senza controllare.
- SceneProps::IsAllowed: si creano solo i template dell'elenco (prima pose salvate e preferiti potevano crearne altri).
- scene_props.txt 9.176 -> 8.932: tolte 55 armi / oggetti a terra (leggono la propria scheda) e 189 con componenti di veicoli,
  IA, movimento, inventari, torrette, ascensori o centraline (RISKY_COMPONENTS in tools/scene_props_list.py).
- Oggetti in mano: fuori teste e braccia del giocatore, claymore_mine, kurt_npc_throwable_knife (IsLeftOutModel).
- src/Game/ObjectGuard: ogni oggetto mai visto nella sessione è scritto in object_being_created.txt prima di crearlo, tolto
  0,5 s dopo che è apparso; se il file c'è ancora al riavvio va in objects_that_crashed.txt e non si offre più. Uno alla volta
  (il secondo oggetto di una posa arriva ~0,6 s dopo).
- src/Game/ObjectTest + UpdateObjectTest: [Probe] TestObjects=1 (config.ini del gioco) crea e toglie da solo tutte le voci Scene a
  gruppi di 8, poi gli oggetti in mano uno a uno; registro probe\objects_test.txt ("crash" = colpevole), riprende dopo un
  crash. Dopo la prova: togliere i colpevoli da scene_props.txt (dist, dist231, dist251) e rimettere TestObjects=0.
  Prova a banco del registro con crash simulati: ok. Copiato nel gioco (2.31) il 26/12, mai avviato. Con probe\objects_test_list.txt si prova un altro elenco (per esempio
  le 244 voci tolte, copia in release\scene_props_tolte_26-12.txt).

### Risultato della prova automatica (2.31, 26/12)
- Finita, nessun crash: 8.932 / 8.932 oggetti Scene creati, 975 oggetti in mano. Nessuna voce tolta da scene_props.txt.
- 155 oggetti in mano non arrivano mai (dopo 4 s): 135 non hanno un modello nel gioco (dischi, BD, shard, chiavi, oggetti di
  missione), 20 ce l'hanno ma il gioco non lo mette in mano. Tolti dal menu 154 (src/Scripting/ItemsNeverHeld.inc, letto da
  APM_ItemKnownWithoutModel); resta mq014_air_braindance, che ha un modello valido. Altri 40 senza parti
  visibili dopo 0,35 s (il controllo normale, a 3 s, li toglie da solo).
- Prova spenta nel config.ini del gioco.

## Menu a due livelli e caricamento parziale (26/12): FATTO, da provare in gioco
- Riga in alto Pose | Face (ognuno la sua libreria); sotto Pose: Body | Hair | Breasts | Clothes, stesse pose, libreria sempre in
  fondo (stessa cartella e selezione). Hands e oggetti in mano solo in Body. "Pose" riapre l'ultima sezione (m_poseSection).
- Due pulsanti fissi, "Load all" e "Load partial" (solo la sezione aperta; al posto di "Load: everything"): APM_LoadPoseSection(nome, sezione) -> 0 non caricata,
  1 caricata, 2 niente di quella sezione. PoseOverrides::LoadSection: Body = scheletro principale + IK + oggetti (capelli,
  seno e vestiti restano); 0-2 = solo quelle ossa, le altre catene ferme ricordate in S().held prima del caricamento perché
  heldGeneration le fa riprendere tutte (vale anche per Annulla). T / A pose con "body only" lasciano capelli e vestiti.
- Da provare: ogni sezione con Load all / Load partial, Annulla dopo un caricamento parziale, posa di un'altra acconciatura.
- Prova a banco (35 controlli: sezioni, Annulla / Ripeti più volte, posa spenta, formato dei file uguale a prima) e revisione
  indipendente: ok. Un osso con pin World caricato su un corpo diverso viene tirato dov'era in quella posa (scritto nel README).
- Copiato nel gioco (2.31) il 26/12, da provare.

## Note
- Cartella download Vortex: C:\Users\ObiOneStenobi\AppData\Roaming\Vortex\downloads\cyberpunk2077
- Gioco: C:\Program Files (x86)\Steam\steamapps\common\Cyberpunk 2077

## Marker sotto 16:9 (26/12): a posto, provato in gioco a 1680x1050 e 1280x1024; hotsampling da confermare
- MeasureScreenTop = (altezza canvas - altezza di m_layer) / 2, letta di continuo, solo sotto 16:9; 16:9 e ultrawide restano
  a 0 (l'ultrawide funziona, confermato dagli utenti).
- Risoluzione dal menu del gioco: l'interfaccia si adatta (3840x2400 a 1680x1050, 3840x3072 a 1280x1024), spostamento 0; per
  circa mezzo secondo resta quella di prima e lo spostamento la segue (120, 336).
- Hotsampling (segnalazione Nexus, Otis, 1728x2160): cambia l'immagine (camera 0.8) ma non l'interfaccia, alta 2160 e centrata:
  spostamento 1320. Verificato sullo screenshot dell'utente (i suoi marker cadono sulle articolazioni), non in gioco: la
  finestra ridimensionata da fuori (senza bordi o Finestra, anche con WM_EXITSIZEMOVE) lascia il gioco in 16:9 e schiaccia
  l'immagine; Otis per Cyberpunk vale dalla 2.51. Da chiedere conferma all'utente, anche per il trascinamento.
- WidgetUtils.LocalToGlobal non va usato per questo: risponde in unità dell'interfaccia.
- Pulsanti Load all / Load partial, Rename e Delete affiancati: provati in gioco.

## Rilascio 1.6.0 (26/12): piano approvato, in corso
1. FATTO: script verificati con redscript 1.0.6 + Codeware 1.23.0 (bundle della 2.31: gli errori restano solo dentro Codeware,
   che usa tipi della 2.51; textOverflowPolicy definito a parte). Da ripetere con il final.redscripts della 2.51.
2. FATTO: versione 1.6.0 in CMakeLists, release\CHANGELOG-1.6.0.md, README con le novità (ossa fisiche, Scene, Mods,
   Favorites, pin Hand), tre build e dist aggiornati. NON ancora in commit.
3. FATTO (26/12, 23:35): gioco alla 2.51 (build 27201887), dist251 copiato e verificato. Vortex ha messo RED4ext 1.32.3, Codeware 1.23.0 e redscript
   0.5.32 (su Nexus redscript è fermo alla 0.5.32 del 22/10; la 1.0.6 è solo su GitHub). Pose e impostazioni dell'utente in
   release\backup_utente_26-12; r6\cache\modded spostata in modded.231. Script verificati con il final.redscripts vero della
   2.51 (3.0.88): 0.5.32 = 0 errori; 1.0.6 = 0 errori nostri, 1 dentro Codeware (GetInnerNode, Codeware.Global.reds:42175,
   secondo l'autore di Codeware difetto di redscript corretto: da vedere in gioco).
   La 0.5.32 va in gioco: requisito della 2.51 cambiato in README e changelog.
4. Prove sulla 2.51: avvio e pulsante; posa e cambio posa con Pose ON; NPC e uscita 2-3 volte; capelli / seno con Load all e
   Load partial; oggetto in ogni mano (uno da Scene), salva e ricarica; palpebre e Look at camera.
5. Le stesse sulla 2.5 (dist, profilo Vortex "2.5 APM", ramo Steam forse 2_5_old: da controllare).
6. Tre zip da dist, dist231, dist251, commit; Nexus e GitHub li carica l'utente. Sonde lasciate nella mod, spente.

### Prima prova sulla 2.51 (26/12, 23:36) e correzioni (build e script ok, dist x3 aggiornati, copiato nella 2.51 il 26/12 alle 23:55; DA RIPROVARE)
- "Unsupported game version" in alto + Look at camera fermo (V e NPC): due agganci mancanti nella 2.51, Deactivate (identificativo
  sparito) e chiamata del menu (inclusa nel gestore). Corretti: AddressHashes.hpp, PhotoModeMenuGuard.cpp (solo APM_GAME_251),
  dettagli in docs/RESEARCH.md "Game 2.51". Senza Deactivate restava anche il giocatore della sessione prima: V creduta in un
  veicolo per 0,5 s alle aperture successive.
- Seno assente su V: non è un errore nostro. Il modello di V ha le 10 ossa, ma il gioco non dà al pupazzo di Photo Mode lo
  scheletro "breasts" che le muove (c'è in player_wa_tpp.ent, non in player_wa_photomode.ent; Judy ce l'ha). Sulla 2.31 lo
  aggiungeva la mod "Breast Jiggle Physics - TPP - FPP and Photomode" (Nexus 3339). Scritto in README e changelog.
  Deciso (26/12): quella mod è indicata tra i facoltativi (README, changelog; su Nexus la aggiunge l'utente ai requisiti), non
  si aggiunge lo scheletro in AdvancedPoseMod. Provata su 2.31, 2.5 e 2.51 (27/12).
- Provati ok dall'utente: seno, capelli e vestiti degli NPC. Da provare: Look at camera (V e NPC), titolo senza avviso, uscita e
  rientro, espressioni e palpebre, capelli e vestiti di V se ne ha.

### Seconda prova sulla 2.51 (26/12 23:57 - 00:02): ok
- Log senza avvisi né errori, nessun crash; "hooks installed", "menu callback hooked", "deactivated" all'uscita. Look at camera di V
  (spento, testa, torso) ed espressioni di V e dell'NPC arrivano alla mod; l'utente conferma che funziona.
- Una sola sessione di Photo Mode: uscita e rientro ripetuti con NPC non rifatti con questa DLL. L'utente prova ora la mod 3339
  (fisica del seno) sulla 2.51.
- 27/12 00:06: mod 3339 messa da Vortex nella 2.51 e attivata con `redMod.exe deploy -root=<gioco>` (Vortex copia i file ma non fa
  l'attivazione REDmod: r6\cache\modded era vuota).
  L'utente conferma: su V funziona (scheletro breasts, 10 ossa usate dal corpo).

### Terza prova sulla 2.51 (27/12 00:07 - 00:09): ok
- Nessun avviso, errore o crash. Uscita con 3 NPC pulita. Seconda apertura su un veicolo (confermato dall'utente): V riconosciuta
  bene come giocatore sul sedile, senza pupazzo.
- Non risultano nei log della 2.51 con la DLL corretta: uscita e rientro a piedi (due aperture di fila), pose salvate e ricaricate,
  Load all / Load partial, oggetto da Scene. Provato: oggetto in mano destra (A-22B Chao).
- PASSO 5 (2.5): prima di avviare la 2.5 spostare r6\cache\modded (contiene script e tweakdb della 2.51, il gioco parte con
  -modded) in modded.251, con ok dell'utente; poi dist\ nel gioco e log.

### Passo 5, prove sulla 2.5 (27/12)
- L'utente è passato direttamente alla 2.5: i quattro controlli finali sulla 2.51 (rientro a piedi, salva/ricarica, Load all / partial,
  oggetto Scene) NON sono stati fatti; si fanno sulla 2.5.
- Ramo Steam `2_5_old` (build 26161058), profilo "2.5 APM" deployato alle 00:12: RED4ext 1.31.0, Codeware 1.21.0, TweakXL 1.12.0,
  CET 1.38.0, redscript 0.5.32 (Vortex mostra nomi vecchi, 1.20.3 e 0.5.31, ma i file sono questi) + mod 3339.
- r6\cache\modded rinominata modded.251. Alle 00:18 gioco 2.5 (3.0.5813403), dist\ copiata e verificata, script ok.
  Mod 3339 attivata con redMod sulla 2.5 (27/12 00:21; percorso da passare come -root="...", altrimenti "No mods found"; qui scrive solo mods.json).
- Prova sulla 2.5 (00:21 - 00:24): l'utente conferma che funziona; nessun errore né crash, agganci ok, uscita pulita con 1 NPC, seno di V
  (10 ossa), Load all su V e NPC. "LoadPose: nothing for section 0" (7 volte) è giusto: Load partial in Hair con pose di un'altra
  acconciatura (dyng_back_chain*, l'NPC ha dyng_front*). Avviso su CriticalSpringDamp: sonda, già noto.
  Non risultano nei log di 2.5 e 2.51: rientro a piedi con la DLL finale, Load partial riuscito, oggetto di Scene, posa salvata
  (provati sulla 2.31, stesso codice).
- Passo 6: zip creati e verificati in release\ (AdvancedPoseMod-1.6.0-game2.5.zip, -game2.31, -game2.51: dalla 1.6.0 tutti hanno la versione del gioco nel nome; DLL = build, script = scripts\).
  Commit 7529aec e push fatti (27/12). Release GitHub pubblicate da Claude con gh (richiesta dell'utente): v1.6.0-CP2.51 (Latest),
  v1.6.0-CP2.5, v1.6.0-CP2.31, zip riscaricati e uguali. Nexus: caricata dall'utente il 27/12
  00:30-00:34, i tre file controllati (SHA256 uguali a release\), 1.5.0 tra gli Old files, requisiti ok. RILASCIO 1.6.0 FATTO.
- Da sistemare su Nexus (utente): changelog 1.6.0 ripetuto 3 volte (uno per file), "(see Optional above)" -> requisiti, manca la riga
  sulla 2.51; descrizione senza capelli/seno/vestiti, Load all / partial, Scene, Pin Hand.
- Sulla 2.31 basta redscript 0.5.31 (provato: script + Codeware 1.20.5 compilano). Nota della release GitHub 2.31 corretta (27/12).
- Dopo il rilascio: messaggio all'utente di Nexus sull'hotsampling.
- gh 2.108.0 installato in C:\Program Files\GitHub CLI (non nel PATH delle sessioni già aperte), collegato dall'utente.
- Cartelle REDmod messe da parte nel gioco: tornando alla 2.31 o alla 2.51 rinominare r6\cache\modded.231 / modded.251 in modded
  (o rifare il deploy REDmod); non avviare con quella di un'altra versione.
- redMod.exe scrive REDmodLog.txt nella cartella da cui lo si lancia: non lanciarlo da questa cartella (il file è in git).

## Selezione dei gizmo e catene insieme (02/01/2027): FATTO dopo la 1.6.0, build x3 e script ok, dist x3 aggiornati, NIENTE provato in gioco, non copiato nel gioco
- Hips difficile da selezionare: causa non trovata (l'utente conferma: succede anche senza altri marker davanti). I marker
  non sono più interattivi: `UpdateMarkerHover`/`PickMarker` (PoseEditor.reds) scelgono ogni frame quello sotto il cursore
  (raggio 12 unità; sul segno disegnato vince il più vicino alla camera, attorno il centro più vicino). Nativo nuovo
  `APM_IsModifierDown` (PhotoModeUIImprovements prende il mouse con Shift/Ctrl/Alt).
- Catene insieme (Hair e Clothes): pulsanti Move All (predefinito) / Nearby / Single, pref "ChainMode". Niente scorciatoie né
  gruppi con nomi (rifiutati dall'utente). Regola: si muove quello che si illumina.
- `src/Pose/ChainLayout.*`: catene collegate dalla posa di riposo (distanza 1,6 x quella dalla vicina, tra 12,5 e 18 cm; una fila
  sopra l'altra non si collega: le file delle giacche sono catene separate; coppie sinistra/destra oltre 8 cm mai dirette).
  Provato sugli scheletri della cartella probe: abito con spacco 5 davanti + 4 dietro, giacche 9 per fila.
- PhotoModeUi.cpp: `GroupFollowers`, RotatePart/MovePart = osso + seguaci, `ApplyAnglesToGroup` (valori del pannello), Reset e
  Physics sull'insieme, catene con pin ferme, con lo specchio solo il lato mosso. `PoseOverrides::Batch` = una sola pubblicazione.
  Formato delle pose invariato.
- Da provare: Hips e altri marker (clic, trascina, destro, dita da vicino, sovrapposti, frecce/anelli, Shift/Ctrl/Alt con
  PhotoModeUIImprovements, pannello, interfaccia nascosta); abito con spacco, giacca/cappotto, capelli lunghi, NPC con All /
  Nearby / Single; Annulla, Reset, Physics, specchio, pin World, salva/carica; seno a ossa singole.
