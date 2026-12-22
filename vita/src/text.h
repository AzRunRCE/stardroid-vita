#pragma once
// The host's own texts (menus, helps, pause, saved games) in the player's language:
// English, French, German or Spanish. The game's texts (briefings, voices, units, the
// buttons of the original screens) come from the player's data, in its own language.
// tr() takes the English text and gives it in the chosen language, in Windows-1252, the
// encoding of the game's fonts and of the host's small font.
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>

namespace vita_text {

enum Language { kEnglish, kFrench, kGerman, kSpanish, kLanguages };
inline const char* const kCodes[kLanguages] = {"en", "fr", "de", "es"};
inline const char* const kNames[kLanguages] = {"English", "Français", "Deutsch", "Español"};

inline int& language() {
	static int value = kEnglish;
	return value;
}

inline int language_from_code(const std::string& code) {
	for (int i = 0; i != kLanguages; ++i)
		if (code == kCodes[i]) return i;
	return -1;
}

// English, French, German, Spanish; UTF-8.
struct Entry {
	const char* text[kLanguages];
};

inline const Entry kEntries[] = {
	// The mission menu
	{{"Campaign", "Campagne", "Kampagne", "Campaña"}},
	{{"Missions", "Missions", "Missionen", "Misiones"}},
	{{"Skirmish", "Escarmouche", "Gefecht", "Escaramuza"}},
	{{"Quick match", "Bataille rapide", "Schnelles Spiel", "Partida rápida"}},
	{{"Boot Camp", "Camp d'entraînement", "Grundausbildung", "Campo de entrenamiento"}},  // its map has no title
	{{"Load a game", "Charger une partie", "Spiel laden", "Cargar partida"}},
	{{"Saved games", "Sauvegardes", "Spielstände", "Partidas guardadas"}},
	{{"(empty)", "(vide)", "(leer)", "(vacío)"}},
	{{"Language", "Langue", "Sprache", "Idioma"}},
	{{"Episode I : Terran", "Épisode I : Terran", "Episode I: Terraner", "Episodio I: Terran"}},
	{{"Episode II : Zerg", "Épisode II : Zerg", "Episode II: Zerg", "Episodio II: Zerg"}},
	{{"Episode III : Protoss", "Épisode III : Protoss", "Episode III: Protoss", "Episodio III: Protoss"}},
	{{"Episode IV : Protoss", "Épisode IV : Protoss", "Episode IV: Protoss", "Episodio IV: Protoss"}},
	{{"Episode V : Terran", "Épisode V : Terran", "Episode V: Terraner", "Episodio V: Terran"}},
	{{"Episode VI : Zerg", "Épisode VI : Zerg", "Episode VI: Zerg", "Episodio VI: Zerg"}},
	// The main menu, the expansion and the races (the original's words in French)
	{{"Single Player", "Un Seul Joueur", "Einzelspieler", "Un jugador"}},
	{{"Select Game Type", "Choisissez le type de partie", "Spieltyp wählen", "Elige el tipo de partida"}},
	{{"Select a starting mission:", "Choisir une Mission de Départ :", "Startmission wählen:", "Elige la misión inicial:"}},
	{{"Multiplayer", "Multijoueur", "Mehrspieler", "Multijugador"}},
	{{"Campaign Editor", "Editeur de Campagne", "Kampagnen-Editor", "Editor de campañas"}},
	{{"Quit", "Quitter", "Beenden", "Salir"}},
	{{"Cancel", "Annuler", "Abbrechen", "Cancelar"}},
	{{"OK", "Ok", "OK", "Aceptar"}},
	{{"Multiplayer is not available yet.", "Le multijoueur n'est pas encore disponible.", "Mehrspieler ist noch nicht verfügbar.",
		"El multijugador aún no está disponible."}},
	{{"Episode", "Episode", "Episode", "Episodio"}},
	{{"Load Saved", "Charger Partie", "Spiel laden", "Cargar partida"}},
	{{"Load Replay", "Charger Replay", "Wiederholung laden", "Cargar repetición"}},
	{{"(no replay)", "(aucun replay)", "(keine Wiederholung)", "(ninguna repetición)"}},
	{{"Games against the computer are kept here when you leave them.", "Les parties contre l'ordinateur sont gardées ici quand vous les quittez.",
		"Partien gegen den Computer werden hier gespeichert, wenn Sie sie verlassen.", "Las partidas contra el ordenador se guardan aquí al salir de ellas."}},
	{{"Length: %1", "Durée : %1", "Dauer: %1", "Duración: %1"}},
	{{"Replay could not be played: ", "Replay illisible : ", "Wiederholung nicht abspielbar: ", "No se pudo ver la repetición: "}},
	{{"Replay", "Replay", "Wiederholung", "Repetición"}},
	{{"Speed: x%1", "Vitesse : x%1", "Tempo: x%1", "Velocidad: x%1"}},
	{{"View: %1", "Vue : %1", "Sicht: %1", "Vista: %1"}},
	{{"everyone", "tous", "alle", "todos"}},
	{{"End of the replay", "Fin du replay", "Ende der Wiederholung", "Fin de la repetición"}},
	{{"Leave the replay", "Quitter le replay", "Wiederholung verlassen", "Salir de la repetición"}},
	// The local network
	{{"Local Network", "Réseau local", "Lokales Netzwerk", "Red local"}},
	{{"Create Game", "Créer une partie", "Spiel erstellen", "Crear partida"}},
	{{"Searching for games on the Wi-Fi network...", "Recherche de parties sur le réseau Wi-Fi...", "Suche nach Spielen im WLAN...",
		"Buscando partidas en la red Wi-Fi..."}},
	{{"Name: %1", "Nom : %1", "Name: %1", "Nombre: %1"}},
	{{"Your name in network games", "Votre nom dans les parties en réseau", "Ihr Name in Netzwerkspielen", "Su nombre en las partidas en red"}},
	{{"The keyboard could not open.", "Le clavier n'a pas pu s'ouvrir.", "Die Tastatur konnte nicht geöffnet werden.", "No se pudo abrir el teclado."}},
	{{"Your address: %1", "Votre adresse : %1", "Ihre Adresse: %1", "Su dirección: %1"}},
	{{"Connect the console to a Wi-Fi network.", "Connectez la console à un réseau Wi-Fi.", "Verbinden Sie die Konsole mit einem WLAN.",
		"Conecte la consola a una red Wi-Fi."}},
	{{"The network could not start: ", "Le réseau n'a pas pu démarrer : ", "Das Netzwerk konnte nicht starten: ", "No se pudo iniciar la red: "}},
	{{"Connecting", "Connexion", "Verbindung", "Conectando"}},
	{{"Waiting for players.", "En attente de joueurs.", "Warten auf Spieler.", "Esperando jugadores."}},
	{{"Waiting for the players to be ready.", "En attente des joueurs prêts.", "Warten, bis die Spieler bereit sind.", "Esperando a que los jugadores estén listos."}},
	{{"Everyone is ready: START begins.", "Tout le monde est prêt : START pour commencer.", "Alle sind bereit: START beginnt.",
		"Todos están listos: START para empezar."}},
	{{"Receiving the map.", "Réception de la carte.", "Die Karte wird empfangen.", "Recibiendo el mapa."}},
	{{"Choose your race, then CROSS when you are ready.", "Choisissez votre race, puis CROIX quand vous êtes prêt.",
		"Wählen Sie Ihr Volk, dann KREUZ, wenn Sie bereit sind.", "Elija su raza y pulse EQUIS cuando esté listo."}},
	{{"Ready. Waiting for the host to begin.", "Prêt. En attente du lancement par l'hôte.", "Bereit. Warten auf den Start durch den Gastgeber.",
		"Listo. Esperando a que el anfitrión empiece."}},
	{{"A player is not ready yet.", "Un joueur n'est pas encore prêt.", "Ein Spieler ist noch nicht bereit.", "Un jugador aún no está listo."}},
	{{"%1 joined the game.", "%1 a rejoint la partie.", "%1 ist dem Spiel beigetreten.", "%1 se ha unido a la partida."}},
	{{"%1 left the game.", "%1 a quitté la partie.", "%1 hat das Spiel verlassen.", "%1 ha abandonado la partida."}},
	{{"Waiting for %1", "En attente de %1", "Warten auf %1", "Esperando a %1"}},
	{{"the host", "l'hôte", "den Gastgeber", "el anfitrión"}},
	{{"The game goes on during the pause.", "La partie continue pendant la pause.", "Das Spiel läuft während der Pause weiter.",
		"La partida sigue durante la pausa."}},
	// The local network's errors (net/session.h)
	{{"The host left the game.", "L'hôte a quitté la partie.", "Der Gastgeber hat das Spiel verlassen.", "El anfitrión ha abandonado la partida."}},
	{{"The connection to the host was lost.", "La connexion avec l'hôte est perdue.", "Die Verbindung zum Gastgeber ist verloren.",
		"Se perdió la conexión con el anfitrión."}},
	{{"The host closed your slot.", "L'hôte a fermé votre place.", "Der Gastgeber hat Ihren Platz geschlossen.", "El anfitrión cerró su lugar."}},
	{{"Two players are needed.", "Il faut deux joueurs.", "Es werden zwei Spieler benötigt.", "Se necesitan dos jugadores."}},
	{{"A player is still receiving the map.", "Un joueur reçoit encore la carte.", "Ein Spieler empfängt noch die Karte.", "Un jugador aún recibe el mapa."}},
	{{"The map has too few start locations.", "La carte a trop peu de positions de départ.", "Die Karte hat zu wenige Startpositionen.",
		"El mapa tiene muy pocas posiciones iniciales."}},
	{{"Invalid message.", "Message invalide.", "Ungültige Nachricht.", "Mensaje no válido."}},
	{{"Invalid turn.", "Tour invalide.", "Ungültige Runde.", "Turno no válido."}},
	{{"The game versions differ.", "Les versions du jeu sont différentes.", "Die Spielversionen sind verschieden.", "Las versiones del juego son distintas."}},
	{{"The game data differ.", "Les données du jeu sont différentes.", "Die Spieldaten sind verschieden.", "Los datos del juego son distintos."}},
	{{"The game has started.", "La partie a commencé.", "Das Spiel hat begonnen.", "La partida ha empezado."}},
	{{"The game is full.", "La partie est complète.", "Das Spiel ist voll.", "La partida está completa."}},
	{{"The games differ.", "Les parties ne sont plus identiques.", "Die Spiele sind nicht mehr gleich.", "Las partidas ya no son iguales."}},
	{{"The map was damaged on its way.", "La carte a été abîmée en route.", "Die Karte wurde unterwegs beschädigt.", "El mapa se dañó por el camino."}},
	{{"The host closed the game.", "L'hôte a fermé la partie.", "Der Gastgeber hat das Spiel geschlossen.", "El anfitrión cerró la partida."}},
	{{"Could not join the game: ", "Impossible de rejoindre la partie : ", "Beitritt nicht möglich: ", "No se pudo unir a la partida: "}},
	{{"Could not create the game: ", "Impossible de créer la partie : ", "Spiel konnte nicht erstellt werden: ", "No se pudo crear la partida: "}},
	{{"Play Custom", "Jeu Personnalisé", "Benutzerdefiniertes Spiel", "Partida personalizada"}},
	// A game created: its map, its rules, its players
	{{"Map", "Carte", "Karte", "Mapa"}},
	{{"Game", "Partie", "Spiel", "Partida"}},
	{{"Players", "Joueurs", "Spieler", "Jugadores"}},
	{{"Next", "Suite", "Weiter", "Siguiente"}},
	{{"Back", "Retour", "Zurück", "Volver"}},
	{{"Leave", "Quitter", "Verlassen", "Salir"}},
	{{"Ready", "Prêt", "Bereit", "Listo"}},
	{{"Not ready", "Plus prêt", "Nicht bereit", "No listo"}},
	{{"Create the lobby", "Créer le salon", "Lobby erstellen", "Crear la sala"}},
	{{"Start the game", "Commencer", "Spiel starten", "Empezar"}},
	{{"All maps", "Toutes", "Alle", "Todos"}},
	{{"1 player", "1 joueur", "1 Spieler", "1 jugador"}},
	{{"%1 players", "%1 joueurs", "%1 Spieler", "%1 jugadores"}},
	{{"Version", "Version", "Version", "Versión"}},
	{{"One on One", "Un contre un", "Eins gegen eins", "Uno contra uno"}},
	{{"Teams", "Par équipes", "Teams", "Por equipos"}},
	{{"Team %1", "Équipe %1", "Team %1", "Equipo %1"}},
	{{"The computers are allied against you.", "Les ordinateurs sont alliés contre vous.", "Die Computer sind gegen Sie verbündet.",
		"Los ordenadores son aliados contra ti."}},
	{{"Each player for himself; the computers are allied.", "Chaque joueur pour soi ; les ordinateurs sont alliés.",
		"Jeder Spieler für sich; die Computer sind verbündet.", "Cada jugador por su cuenta; los ordenadores son aliados."}},
	{{"Everyone for himself, the computers too.", "Chacun pour soi, les ordinateurs aussi.", "Jeder für sich, auch die Computer.",
		"Todos contra todos, también los ordenadores."}},
	{{"A duel: two players only.", "Un duel : deux joueurs seulement.", "Ein Duell: nur zwei Spieler.", "Un duelo: solo dos jugadores."}},
	{{"Each player is in a team; allies share what they see.", "Chaque joueur a une équipe ; les alliés partagent leur vue.",
		"Jeder Spieler gehört zu einem Team; Verbündete teilen ihre Sicht.", "Cada jugador tiene un equipo; los aliados comparten su visión."}},
	{{"The map has its own rules, units and objectives.", "La carte a ses propres règles, unités et objectifs.",
		"Die Karte hat eigene Regeln, Einheiten und Ziele.", "El mapa tiene sus propias reglas, unidades y objetivos."}},
	{{"Put the players in at least two teams.", "Répartissez les joueurs dans au moins deux équipes.",
		"Verteilen Sie die Spieler auf mindestens zwei Teams.", "Reparta a los jugadores en al menos dos equipos."}},
	{{"Yellow: where the players start.", "En jaune : les positions de départ.", "Gelb: die Startpositionen.", "En amarillo: las posiciones iniciales."}},
	{{"Green: you. Red: the computers.", "En vert : vous. En rouge : les ordinateurs.", "Grün: Sie. Rot: die Computer.", "En verde: tú. En rojo: los ordenadores."}},
	{{"Again to send %1 away.", "Encore une fois pour renvoyer %1.", "Noch einmal, um %1 wegzuschicken.", "Otra vez para echar a %1."}},
	{{"receiving the map", "reçoit la carte", "empfängt die Karte", "recibe el mapa"}},
	{{"ready", "prêt", "bereit", "listo"}},
	{{"not ready yet", "pas encore prêt", "noch nicht bereit", "aún no está listo"}},
	// The custom game
	{{"Game Type", "Type de Partie", "Spieltyp", "Tipo de partida"}},
	{{"Melee", "Mêlée", "Nahkampf", "Cuerpo a cuerpo"}},
	{{"Free For All", "Chacun pour soi", "Jeder gegen jeden", "Todos contra todos"}},
	{{"Use Map Settings", "Utiliser les réglages de la carte", "Karteneinstellungen", "Ajustes del mapa"}},
	{{"Difficulty", "Difficulté", "Schwierigkeit", "Dificultad"}},
	{{"You", "Vous", "Sie", "Tú"}},
	{{"Computer", "Ordinateur", "Computer", "Ordenador"}},
	{{"Closed", "Fermé", "Geschlossen", "Cerrado"}},
	{{"Open", "Ouvert", "Offen", "Libre"}},
	{{"Badlands", "Marais", "Ödland", "Tierras yermas"}},
	{{"Space", "Espace", "Weltraum", "Espacio"}},
	{{"Installation", "Installation", "Anlage", "Instalación"}},
	{{"Ashworld", "Cendres", "Aschewelt", "Mundo de ceniza"}},
	{{"Jungle", "Jungle", "Dschungel", "Jungla"}},
	{{"Desert", "Désert", "Wüste", "Desierto"}},
	{{"Ice", "Glace", "Eis", "Hielo"}},
	{{"Twilight", "Ombre", "Zwielicht", "Crepúsculo"}},
	{{"Add at least one computer.", "Ajoutez au moins un ordinateur.", "Fügen Sie mindestens einen Computer hinzu.", "Añade al menos un ordenador."}},
	// The quick match's and the scenarios' pages
	{{"Scenarios", "Scénarios", "Szenarien", "Escenarios"}},
	{{"scenarios", "scénarios", "Szenarien", "escenarios"}},
	{{"maps", "cartes", "Karten", "mapas"}},
	{{"players", "joueurs", "Spieler", "jugadores"}},
	{{"Race", "Race", "Rasse", "Raza"}},
	{{"Opponents", "Adversaires", "Gegner", "Rivales"}},
	{{"Their race", "Race adverse", "Gegnerrasse", "Raza rival"}},
	{{"Level", "Niveau", "Stufe", "Nivel"}},
	{{"Random", "Aléatoire", "Zufällig", "Aleatoria"}},
	{{"Easy", "Facile", "Leicht", "Fácil"}},
	{{"Normal", "Normal", "Normal", "Normal"}},
	{{"Hard", "Difficile", "Schwer", "Difícil"}},
	{{"Copy the game's Maps folder to ux0:data/StarDroid/maps/ to play its maps.",
		"Copiez le dossier Maps du jeu dans ux0:data/StarDroid/maps/ pour jouer ses cartes.",
		"Kopieren Sie den Ordner Maps des Spiels nach ux0:data/StarDroid/maps/, um seine Karten zu spielen.",
		"Copia la carpeta Maps del juego en ux0:data/StarDroid/maps/ para jugar sus mapas."}},
	{{"Reading the maps", "Lecture des cartes", "Karten werden gelesen", "Leyendo los mapas"}},
	{{"Map could not be loaded: ", "Carte impossible à charger : ", "Karte konnte nicht geladen werden: ", "No se pudo cargar el mapa: "}},
	{{"Copy campaign.mpq to ux0:data/StarDroid/, or the INSTALL.EXE of the %1 CD to ux0:data/StarDroid/%2/, to play these missions.",
		"Copiez campaign.mpq dans ux0:data/StarDroid/, ou INSTALL.EXE du CD %1 dans ux0:data/StarDroid/%2/, pour jouer ces missions.",
		"Kopieren Sie campaign.mpq nach ux0:data/StarDroid/ oder die INSTALL.EXE der %1-CD nach ux0:data/StarDroid/%2/, um diese Missionen zu spielen.",
		"Copia campaign.mpq en ux0:data/StarDroid/, o el INSTALL.EXE del CD de %1 en ux0:data/StarDroid/%2/, para jugar estas misiones."}},
	{{"To save: START during the game, then Save.", "Pour sauvegarder : START pendant la partie, puis Sauvegarder.",
		"Speichern: START im Spiel, dann Speichern.", "Para guardar: START durante la partida y luego Guardar."}},
	{{"Mission texts and voices stay in the language of your game data.",
		"Les textes et les voix des missions restent dans la langue de vos données du jeu.",
		"Missionstexte und Stimmen bleiben in der Sprache Ihrer Spieldaten.",
		"Los textos y las voces de las misiones siguen en el idioma de tus datos del juego."}},
	{{"Mission could not be loaded: ", "Mission impossible à charger : ", "Mission konnte nicht geladen werden: ",
		"No se pudo cargar la misión: "}},
	{{"Saved game could not be loaded: ", "Sauvegarde impossible à charger : ", "Spielstand konnte nicht geladen werden: ",
		"No se pudo cargar la partida: "}},
	{{"Unreadable saved game: ", "Sauvegarde illisible : ", "Spielstand unlesbar: ", "Partida ilegible: "}},
	{{"Unknown mission in the saved game", "Mission inconnue dans la sauvegarde", "Unbekannte Mission im Spielstand",
		"Misión desconocida en la partida"}},
	{{"Damaged saved game", "Sauvegarde abîmée", "Spielstand beschädigt", "Partida dañada"}},
	{{"Not a saved game", "Pas une sauvegarde", "Kein Spielstand", "No es una partida guardada"}},
	{{"Unknown saved game version", "Version de sauvegarde inconnue", "Unbekannte Spielstand-Version", "Versión de partida desconocida"}},
	{{"Cannot write ", "Impossible d'écrire ", "Schreiben unmöglich: ", "No se puede escribir "}},
	{{"Memory card full?", "Carte mémoire pleine ?", "Speicherkarte voll?", "¿Tarjeta de memoria llena?"}},
	// The briefing
	// The game
	{{"Objectives", "Objectifs", "Ziele", "Objetivos"}},
	{{"Loading", "Chargement", "Laden", "Cargando"}},
	{{"Victory", "Victoire", "Sieg", "Victoria"}},
	{{"Defeat", "Défaite", "Niederlage", "Derrota"}},
	{{"Menu", "Menu", "Menü", "Menú"}},
	{{"Next mission", "Mission suivante", "Nächste Mission", "Siguiente misión"}},
	{{"Retry", "Recommencer", "Neu starten", "Reintentar"}},
	{{"Pause", "Pause", "Pause", "Pausa"}},
	{{"Resume", "Reprendre", "Weiter", "Seguir"}},
	{{"Save", "Sauvegarder", "Speichern", "Guardar"}},
	{{"Controls", "Commandes", "Steuerung", "Controles"}},
	{{"Mission menu", "Menu des missions", "Missionsmenü", "Menú de misiones"}},
	{{"Leave the game", "Quitter la partie", "Spiel verlassen", "Salir de la partida"}},
	{{"Game loaded.", "Partie chargée.", "Spiel geladen.", "Partida cargada."}},
	{{"Game saved in slot %1.", "Partie sauvegardée, emplacement %1.", "Spiel gespeichert, Platz %1.", "Partida guardada, ranura %1."}},
	{{"Save failed: ", "Échec de la sauvegarde : ", "Speichern fehlgeschlagen: ", "Error al guardar: "}},
	{{"Test battle: %1 units", "Bataille de test : %1 unités", "Testschlacht: %1 Einheiten", "Batalla de prueba: %1 unidades"}},
	{{"Wave %1: %2 units", "Vague %1 : %2 unités", "Welle %1: %2 Einheiten", "Oleada %1: %2 unidades"}},
	// The performance counter
	{{"Speed %1 %", "Vitesse %1 %", "Tempo %1 %", "Velocidad %1 %"}},
	{{"Draw %1 ms", "Dessin %1 ms", "Zeichnen %1 ms", "Dibujo %1 ms"}},
	{{"Upload %1 ms", "Envoi %1 ms", "Upload %1 ms", "Envío %1 ms"}},
	{{"%1 units", "%1 unités", "%1 Einheiten", "%1 unidades"}},
	// The pause's help: buttons, then what they do (panels.h)
	{{"Arrows", "Flèches", "Pfeile", "Flechas"}},
	{{"Left stick", "Stick gauche", "Linker Stick", "Stick izquierdo"}},
	{{"Pointer; at the edge, camera", "Pointeur ; au bord, caméra", "Zeiger; am Rand, Kamera", "Puntero; en el borde, cámara"}},
	{{"Right stick", "Stick droit", "Rechter Stick", "Stick derecho"}},
	{{"Camera", "Caméra", "Kamera", "Cámara"}},
	{{"Select; hold: circle, or box with the stick", "Choisir ; maintenir : cercle, ou cadre au stick", "Auswählen; halten: Kreis, mit Stick Rahmen", "Elegir; mantener: círculo, o marco con stick"}},
	{{"Fighters on the screen, then the next ones", "Combattants à l'écran, puis les suivants", "Kämpfer im Bild, dann die nächsten", "Combatientes en pantalla, luego los demás"}},
	{{"Next idle worker", "Ouvrier inactif suivant", "Nächster untätiger Arbeiter", "Siguiente obrero inactivo"}},
	{{"No idle worker.", "Aucun ouvrier inactif.", "Kein untätiger Arbeiter.", "Ningún obrero inactivo."}},
	{{"Order", "Donner un ordre", "Befehl geben", "Dar una orden"}},
	{{"Attack", "Attaquer", "Angreifen", "Atacar"}},
	{{"Choose a command", "Choisir une commande", "Befehl wählen", "Elegir un comando"}},
	{{"Groups 1 to 4", "Groupes 1 à 4", "Gruppen 1 bis 4", "Grupos 1 a 4"}},
	{{"Store the group", "Enregistrer le groupe", "Gruppe speichern", "Guardar el grupo"}},
	{{"Add to the selection", "Ajouter à la sélection", "Zur Auswahl hinzufügen", "Añadir a la selección"}},
	{{"Queue the order", "Ordre à la suite", "Befehl anhängen", "Orden en cola"}},
	{{"Hold position", "Tenir la position", "Position halten", "Mantener la posición"}},
	{{"Stop", "Stop", "Stopp", "Detener"}},
	{{"Last alert", "Dernière alerte", "Letzte Warnung", "Última alerta"}},
	{{"Performance counter", "Compteur de performances", "Leistungsanzeige", "Contador de rendimiento"}},
	{{"Test battle", "Bataille de test", "Testschlacht", "Batalla de prueba"}},
	{{"Quit StarDroid", "Quitter StarDroid", "StarDroid beenden", "Salir de StarDroid"}},
	{{"Touch", "Tactile", "Touch", "Táctil"}},
	{{"Tap to choose, drag for the camera", "Toucher pour choisir, glisser pour la caméra", "Tippen zum Wählen, ziehen für die Kamera", "Tocar para elegir, arrastrar para la cámara"}},
	{{"Hold then drag to draw a box", "Maintenir puis glisser pour un cadre", "Halten, dann ziehen für einen Rahmen", "Mantener y arrastrar para un marco"}},
};

// UTF-8 to Windows-1252; what it cannot say becomes '?'.
inline std::string cp1252(const char* utf8) {
	static const std::pair<unsigned, unsigned char> kExtra[] = {
		{0x2019, 0x92}, {0x2018, 0x91}, {0x201c, 0x93}, {0x201d, 0x94}, {0x2013, 0x96}, {0x2014, 0x97},
		{0x2026, 0x85}, {0x0153, 0x9c}, {0x0152, 0x8c}, {0x20ac, 0x80}, {0x00b7, 0xb7}};
	std::string out;
	for (const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8); *p;) {
		unsigned code = *p++;
		int more = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : code >= 0xc0 ? 1 : 0;
		if (more) code &= 0x3f >> more;
		for (; more && (*p & 0xc0) == 0x80; --more) code = code << 6 | (*p++ & 0x3f);
		if (code < 0x100) {
			out += char(code);
			continue;
		}
		char replacement = '?';
		for (auto& e : kExtra)
			if (e.first == code) replacement = char(e.second);
		out += replacement;
	}
	return out;
}

// The English text in the chosen language, for the fonts. Unknown texts stay as given.
inline const std::string& tr(const char* english) {
	static std::map<std::pair<int, std::string>, std::string> cache;
	const auto key = std::make_pair(language(), std::string(english));
	const auto found = cache.find(key);
	if (found != cache.end()) return found->second;
	const char* chosen = english;
	for (const Entry& e : kEntries)
		if (!strcmp(e.text[kEnglish], english)) {
			chosen = e.text[language()];
			break;
		}
	return cache[key] = cp1252(chosen);
}

// tr() with %1, %2... replaced.
inline std::string tr(const char* english, std::initializer_list<std::string> values) {
	std::string text = tr(english);
	int n = 1;
	for (const std::string& value : values) {
		const std::string mark = "%" + std::to_string(n++);
		const size_t at = text.find(mark);
		if (at != std::string::npos) text.replace(at, mark.size(), value);
	}
	return text;
}

}  // namespace vita_text
