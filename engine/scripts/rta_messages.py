"""In-game prompts for the original US and PAL text banks."""
import json
import re

# English, French, German, Spanish. The original formatter consumes arguments
# in order. Drop trailing hardware labels and slot numbers, never shift a value.
TEXT = {}


def add(keys, en, fr, de, es):
    for key in keys.split():
        TEXT[key] = en, fr, de, es


add("menu_localplayers_explain", "How many local players?", "Combien de joueurs en local ?",
    "Wie viele lokale Spieler?", "¿Cuántos jugadores locales?")
add("controllerOutMsg", "Controller %s disconnected. Reconnect it to continue.",
    "Manette %s déconnectée. Rebranchez-la pour continuer.",
    "Controller getrennt. Zum Fortfahren wieder verbinden.",
    "Mando %s desconectado. Vuelve a conectarlo para continuar.")
add("MemcardNeedPad", "This %d-player save requires %d controllers.",
    "Cette partie à %d joueurs nécessite %d manettes.",
    "Für diesen Spielstand mit %d Spielern sind %d Controller nötig.",
    "Esta partida de %d jugadores requiere %d mandos.")

add("MemcardPS2", "Game progress", "Progression", "Spielfortschritt", "Progreso")
add("MemcardError ConfigError", "Cannot access save data.", "Sauvegardes inaccessibles.",
    "Kein Zugriff auf Spielstände.", "Error al acceder a los datos.")
add("ConfigTitle MemcardSaveConfigPost", "Save settings", "Paramètres", "Optionen", "Ajustes")
add("MemcardSaveConfig1 MemcardSaveConfig2", "Saving settings...", "Enregistrement...",
    "Speichere Optionen...", "Guardando ajustes...")
add("MemcardCantSaveConfig", "Could not save settings.", "Échec de l'enregistrement.",
    "Speichern fehlgeschlagen.", "Error al guardar ajustes.")
add("accessConfig", "Loading settings...", "Chargement des paramètres...",
    "Lade Einstellungen...", "Cargando ajustes...")
add("ConfigRequestPort1 Memcard2SlotSelectionTitle Memcard2SlotSelection",
    "Choose a save slot", "Choisir un slot", "Platz wählen", "Elegir ranura")
add("memcardSlotNum", "Slot %s", "Slot %s", "Platz %s", "Ranura %s")
add("MemcardFormat ConfigFormat1", "Reset save data?", "Réinitialiser ?", "Speicher löschen?", "¿Reiniciar datos?")
add("Memcard2NoConfigFiles", "No save data found. Create it now?", "Aucune sauvegarde. Créer les données ?",
    "Keine Speicherdaten. Jetzt anlegen?", "No hay datos guardados. ¿Crearlos ahora?")
add("Memcard2NotFormatted", "Save data has not been set up.", "Données non initialisées.",
    "Speicherdaten nicht eingerichtet.", "Datos sin inicializar.")
add("Memcard2BadFormat", "Save setup failed. Check write access and try again.",
    "Création impossible. Vérifiez les droits d'écriture.",
    "Einrichtung fehlgeschlagen. Schreibrechte prüfen.",
    "Error al crear datos. Comprueba los permisos de escritura.")
add("Memcard2FormatWait initFiles", "Preparing save data...", "Préparation des sauvegardes...",
    "Bereite Speicherdaten vor...", "Preparando datos...")
add("MemcardFormatGood", "Save data ready.", "Données prêtes.", "Daten bereit.", "Datos listos.")
add("ConfigNeedSpace1", "Need %d KB of free space.", "Il faut %d Ko libres.",
    "%d KB freier Speicher nötig.", "Se necesitan %d KB libres.")
add("MemcardNeedFreeSpaceBrowser Memcard2NeedSpace Memcard2NeedSpace2",
    "Not enough disk space. Free up space and retry.", "Espace insuffisant. Libérez de la place.",
    "Zu wenig Speicherplatz. Bitte Platz schaffen.", "Falta espacio. Libera espacio en disco.")
add("Memcard2NoneBoot Memcard2NoneBootEuro Memcard2None memcardNoCardsFound MemcardMissingError MemcardMissingError2",
    "Save storage unavailable.", "Sauvegarde indisponible.",
    "Speicher nicht verfügbar.", "Almacenamiento no disponible.")
add("Memcard2Delete memcardDeleteGame", "Deleting save...", "Suppression...", "Lösche Spielstand...", "Borrando partida...")
add("MemcardConfirmDeletePAL", "Delete save %d?", "Supprimer la partie %d ?", "Spielstand %d löschen?", "¿Borrar la partida %d?")
add("MemcardConfirmDelete", "Delete", "Supprimer la", "Spielstand", "¿Borrar la")
add("MemcardDeleteSlot", "save %d?", "partie %d ?", "%d löschen?", "partida %d?")
add("MemcardConfirmOverwrite", "Overwrite save %d?", "Écraser la partie %d ?", "Spiel %d überschreiben?", "¿Sobrescribir %d?")
add("Memcard2OverwriteMsg", "Updating save...", "Mise à jour...", "Aktualisiere Spielstand...", "Actualizando partida...")
add("Memcard2SaveMsg Memcard3SaveMsg", "Saving progress...", "Sauvegarde...", "Speichere Spielstand...", "Guardando partida...")
add("memcardLoadGame", "Loading game...", "Chargement...", "Lade Spiel...", "Cargando partida...")
add("access2 memcardPS2Search", "Checking saves...", "Vérification des sauvegardes...", "Prüfe Spielstände...", "Comprobando partidas...")
add("MemcardNoLevels MemcardNoLevels2 Memcard2NoDataLoad", "No saved games found.", "Aucune sauvegarde.",
    "Keine Spielstände gefunden.", "No hay partidas guardadas.")
add("MemcardCantSave MemcardCantSave2", "Save failed. Try again.", "Échec de la sauvegarde.",
    "Speichern fehlgeschlagen.", "Error al guardar.")
add("CantLoad2 MemcardCantLoad", "Load failed. Try another save.", "Échec du chargement.",
    "Laden fehlgeschlagen.", "Error al cargar.")
add("MemcardCantOverwrite", "Overwrite failed. Try a new save.", "Échec du remplacement. Créez une sauvegarde.",
    "Überschreiben fehlgeschlagen. Neuen Spielstand anlegen.", "Error al sobrescribir. Crea otra partida.")
add("MemcardImportError", "Import failed. Check the saved hero.", "Échec de l'importation. Vérifiez le héros.",
    "Import fehlgeschlagen. Helden prüfen.", "Error al importar. Comprueba el héroe.")
add("BadSlotSize", "Cannot read this save. The data may be damaged.",
    "Sauvegarde illisible. Les données sont peut-être endommagées.",
    "Spielstand nicht lesbar. Die Daten sind eventuell beschädigt.",
    "No se puede leer la partida. Puede estar dañada.")

add("networkText1", "No valid network settings found.", "Paramètres réseau introuvables.",
    "Keine gültigen Netzwerkeinstellungen.", "No hay ajustes de red válidos.")
add("networkText2 networkStatus69", "Checking network...", "Vérification du réseau...",
    "Prüfe Netzwerk...", "Comprobando red...")
add("networkText3 networkText68", "Cannot access network settings. Check your connection.",
    "Paramètres réseau inaccessibles. Vérifiez la connexion.",
    "Netzwerkeinstellungen nicht verfügbar. Verbindung prüfen.",
    "No se puede acceder a los ajustes de red. Comprueba la conexión.")
add("networkText4 networkText71", "Network settings are invalid.  %c Reset settings   %c Cancel",
    "Paramètres réseau invalides.  %c Réinitialiser   %c Annuler",
    "Ungültige Netzwerkeinstellungen.  %c Zurücksetzen   %c Abbrechen",
    "Ajustes de red no válidos.  %c Restablecer   %c Cancelar")
add("networkStatus39", "Network ready.", "Réseau prêt.", "Netzwerk bereit.", "Red lista.")
add("networkStatus63", "Network disconnected.", "Réseau déconnecté.", "Verbindung getrennt.", "Red desconectada.")
add("networkStatus43 networkStatus44 networkStatus45 networkStatus60 networkStatus67",
    "Connecting...", "Connexion...", "Verbinde...", "Conectando...")
add("networkStatus46 networkStatus47 networkStatus48", "Connection failed", "Échec réseau", "Netzwerkfehler", "Error de red")
add("networkStatus49 networkStatus56", "Sign-in failed (%d). Try again later.", "Échec de connexion (%d). Réessayez plus tard.",
    "Anmeldung fehlgeschlagen (%d). Später erneut versuchen.", "Error de acceso (%d). Inténtalo más tarde.")
add("networkStatus51", "Offline (%d)", "Hors ligne (%d)", "Offline (%d)", "Sin red (%d)")
add("networkStatus52 networkStatus53 networkStatus58", "Ready (%d)", "Prêt (%d)", "Bereit (%d)", "Listo (%d)")
add("networkStatus54 networkStatus59", "Connecting (%d)", "Connexion (%d)", "Verbinde (%d)", "Conexión (%d)")
add("networkStatus55", "Signed in", "Connecté", "Angemeldet", "Conectado")
for number in range(5, 17):
    code = 96+number if number < 13 else 388+number
    keys = f"networkText{number}" + (" networkStatus50" if number == 9 else "")
    if number == 5:
        reason = ("Server busy", "Serveur occupé", "Server ausgelastet", "Servidor ocupado")
    elif number <= 8:
        reason = ("Service unavailable", "Service indisponible", "Dienst nicht verfügbar", "Servicio no disponible")
    elif number in (14, 15):
        reason = ("Game data check failed", "Données du jeu invalides", "Spieldaten ungültig", "Datos de juego no válidos")
    else:
        reason = ("Sign-in failed", "Échec de connexion", "Anmeldung fehlgeschlagen", "Error de acceso")
    add(keys, *(f"{s} (-{code})" for s in reason))
for number in (20, 26, 28, 29, 30, 36):
    add(f"networkText{number}", *(f"{s} (-{590+number})" for s in
        ("Server unreachable", "Serveur inaccessible", "Server nicht erreichbar", "Servidor inaccesible")))

add("chatTitle", "Chat settings", "Options du chat", "Chatoptionen", "Ajustes de chat")
add("createTitle", "Create account", "Créer un compte", "Konto erstellen", "Crear cuenta")
add("loginTitle", "Sign in", "Connexion", "Anmelden", "Iniciar sesión")
add("statusTitle", "Online status", "Statut en ligne", "Onlinestatus", "Estado en línea")
add("clientText4", "Name already in use.", "Nom déjà utilisé.", "Name bereits vergeben.", "Nombre en uso.")
add("clientText5", "Sign-in failed. Check your account details.", "Échec de connexion. Vérifiez vos identifiants.",
    "Anmeldung fehlgeschlagen. Zugangsdaten prüfen.", "Comprueba tus datos de acceso.")
add("clientText11", "Server error", "Erreur serveur", "Serverfehler", "Error del servidor")
add("clientText61", "Invalid account", "Compte non valide", "Ungültiges Konto", "Cuenta no válida")
add("createStatus10", "Creating account...", "Création du compte...", "Erstelle Konto...", "Creando cuenta...")
add("loginModalMsg4 selectModalMsg33", "Connection lost", "Connexion perdue", "Verbindung verloren", "Conexión perdida")
add("loginModalMsg5", "Connecting...", "Connexion...", "Verbinde...", "Conectando...")
add("selectModalMsg40", "Sign out?", "Se déconnecter ?", "Abmelden?", "¿Cerrar sesión?")
add("loginText13", "Check your details and choose a chat name.", "Vérifiez vos données et choisissez un pseudo.",
    "Daten prüfen und Chatnamen wählen.", "Comprueba tus datos y elige un alias.")
add("mainText2 mainText3 mainText4 selectText1 selectText2", "Welcome!", "Bienvenue !", "Willkommen!", "¡Bienvenido!")


def replacements(disc, models):
    from con_entry_assets import vocabulary
    # Use the language of the actual game text, independent of OS locale.
    banks = models(disc, ["gtext", "gtext_fr", "gtext_de", "gtext_sp"], ".uni")
    rows = {}
    for language, bank in enumerate(banks):
        for raw, entry in vocabulary(bank["gtext"]):
            key = raw.decode("ascii")
            options = TEXT.get(key) or TEXT.get(key.removesuffix("PAL"))
            if not options:
                continue
            source = entry[(len(raw)+2)&~1:-2].decode("utf-16le")
            text = options[language]
            args = re.findall(r"%[csd]", source)
            if (len(raw)>=64 or len(source)>=512 or len(text.encode("utf-16le"))>2*len(source)
                    or re.findall(r"%[csd]", text)!=args[:text.count("%")]):
                raise ValueError(f"Unsafe UI replacement for {key} in bank {language}")
            signature = 0
            for char in source:
                signature = (signature*31 + ord(char)) & 0xffffffff
            # Some untranslated messages occur verbatim in multiple banks.
            rows.setdefault((key, len(source), signature), text)
    return rows


def hook(disc, models):
    rows = replacements(disc, models)
    entries = "\n".join(f'            {{"{key}",{size},{signature}u,u{json.dumps(text)}}},'
                        for (key,size,signature),text in sorted(rows.items()))
    # Only touch the existing value after a successful lookup. Checking its
    # original length also protects adjacent keys and repeated lookups.
    return """
    if (c.r[2].d[0] == 0) {
        struct Prompt { std::string_view key; unsigned size, signature; const char16_t* text; };
        static constexpr Prompt prompts[] = {
""" + entries + """
        };
        const auto key = c.r[29].w[0];
        const auto addr = (ld32(c.r[17].w[0]) + c.r[18].w[0] + 2u) & ~1u;
        char name[64];
        unsigned n=0;
        while(n<sizeof(name) && ld8(key+n)){name[n]=ld8(key+n); ++n;}
        const std::string_view id(name,n);
        auto p=std::lower_bound(std::begin(prompts),std::end(prompts),id,
            [](const Prompt& row,std::string_view k){return row.key<k;});
        if(p!=std::end(prompts) && p->key==id){
            unsigned size=0, signature=0;
            while(size<512 && ld16(addr+2*size)){
                signature=signature*31u+ld16(addr+2*size);
                ++size;
            }
            for(;p!=std::end(prompts) && p->key==id;++p){
                if(p->size!=size || p->signature!=signature)continue;
                unsigned i=0;
                for(;p->text[i];++i)st16(addr+2*i,p->text[i]);
                st16(addr+2*i,0);
                break;
            }
        }
    }"""
