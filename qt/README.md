# OffRoad Qt

Cette application C++20 et Qt 6 prépare une sortie hors ligne à partir des cartes vectorielles OsmAnd. Elle ouvre les OBF, dessine la carte, cherche des lieux, calcule les itinéraires et écrit les GPX et les roadbooks en PDF. Tout cela fonctionne sans Java, sans Android et sans Python.

## Démarrer

Depuis la racine du dossier, exécuter `./offroad-qt`. Le premier affichage est centré sur Toulouse. L’application utilise les cartes présentes dans `~/.OffRoad/maps/`. Elle lit les cartes sans les modifier et enregistre ses préférences et ses favoris séparément, dans `$XDG_CONFIG_HOME/OffRoadQt/planner.ini` ou `~/.config/OffRoadQt/planner.ini`.

Pour ajouter **OffRoad Qt — VTT, moto et randonnée** au menu KDE, placer le dossier à son emplacement définitif puis exécuter `./offroad-qt --installer`. Le lanceur pointe vers l’exécutable de ce dossier. Relancer cette commande après un déplacement. Elle utilise le répertoire de données XDG du compte courant et conserve les associations de fichiers GPX. Le lanceur permet de transmettre plusieurs GPX dans une seule fenêtre pour les comparer. Aucun droit administrateur n’est requis.

## Trouver un lieu dans le monde

Dans un nouveau projet, utiliser **Ctrl+K** et saisir `Andorre-la-Vieille`. Les suggestions pendant la frappe viennent des cartes installées. Quand les résultats locaux sont absents ou peu pertinents, **Chercher dans le monde** arrive en tête. Sinon, cliquer sur le globe du champ ou taper **Maj+Entrée** pour lancer directement la recherche mondiale.

1. Vérifier le nom et le pays. Cliquer sur la ligne ou utiliser les flèches puis **Entrée**. La carte se centre sur le lieu. Le repère **+** permet de l’ajouter à l’itinéraire. Si l’on a commencé par cliquer sur **Départ** ou **Arrivée**, le résultat remplit directement cette étape.
2. OffRoad détermine localement la région qui contient le point à partir des [limites OsmAnd](https://github.com/osmandapp/OsmAnd-resources/blob/master/countries-info/regions.ocbf.readme) et du [catalogue des cartes](https://download.osmand.net/list). Si la carte manque, son téléchargement démarre dans le dossier OBF actif. Les autres cartes sont conservées. La taille et la progression s’affichent sous la barre du haut. Certaines régions occupent plusieurs centaines de Mio.
3. **Annuler** interrompt le transfert. **Fond** permet de le relancer. En cas d’erreur, vérifier la connexion et l’espace disque puis choisir **Réessayer**. Après vérification du fichier, la carte détaillée est chargée immédiatement. Le calcul devient possible hors connexion dans la zone couverte.
4. **Fond** ou **Ctrl+G** affiche les fonds proposés pour ce lieu tant qu’il reste à l’écran. OffRoad vérifie les dossiers Bayo CartoExploreur et les fichiers Garmin TOPO déjà enregistrés. Pour la France, les séries IGN en ligne sont proposées selon le territoire. À l’étranger, les choix dépendent des fichiers disponibles.
5. Pour traverser une frontière, rechercher également un lieu de l’autre côté. Lorsque plusieurs régions couvrent le même point, la plus petite est proposée en premier et les autres sont disponibles dans **Fond**. Par exemple, à Monaco on peut aussi prendre la carte des Alpes-Maritimes.

**Exemple par coordonnées.** Saisir `42.4979, 1.5032` et valider. Les coordonnées sont lues directement sur le poste. Si la carte locale manque, OffRoad utilise le même mécanisme pour trouver la région et l’installer. La couverture dépend des données OpenStreetMap et des cartes standard publiées par OsmAnd. La projection de la carte s’arrête aux environs de 85° de latitude.

### Réseau et confidentialité

- **Recherche de noms.** La validation de la recherche mondiale envoie le texte saisi à [Photon](https://github.com/komoot/photon#demo-server) sur les données des [contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright). Les résultats récents sont gardés en mémoire pour la session. Le serveur public est prévu pour un usage occasionnel et peut limiter les requêtes. En cas d’indisponibilité, les résultats locaux restent accessibles.
- **Cartes régionales.** OffRoad demande le catalogue, les limites puis les archives des régions nécessaires à OsmAnd. Le catalogue est mis en cache pendant quatorze jours et reste réutilisable en cas de panne. Les fichiers OBF téléchargés restent sur disque. Le GPX et l’historique ne sont pas envoyés.
- **Aperçu OSM en ligne.** Pendant le chargement après une recherche mondiale, la case active un [aperçu OpenStreetMap](https://operations.osmfoundation.org/policies/tiles/). Le serveur reçoit les numéros des tuiles visibles, qui situent la zone consultée. Décocher la case coupe l’aperçu en laissant le téléchargement régional se poursuivre. Il est désactivé au départ pour les coordonnées. L’aperçu ne sert ni à la navigation hors connexion ni au calcul.
- **Autres serveurs.** `OFFROAD_PHOTON_URL` définit l’URL complète du point d’entrée de recherche d’une instance Photon. `OFFROAD_OSMAND_URL` définit la racine d’un miroir fournissant `regions.ocbf`, `get_indexes` et `download`. `OFFROAD_OSM_TILES` accepte la racine d’un service XYZ en PNG ou `off` pour couper l’aperçu. Utiliser HTTPS, ou HTTP en boucle locale pour les essais.

## Voir la carte seule

**Maj+F11** affiche la carte sur tout l’écran, même depuis une fenêtre normale. Une seconde pression ou **Échap** rétablit les volets, le profil et l’état de la fenêtre. La même commande est disponible avec **Maj+clic** sur l’icône plein écran en haut à droite. **F11** reste le plein écran de l’application avec ses panneaux.

La bascule conserve le centre et le zoom. **F** cadre le parcours dans la place disponible. La molette, le déplacement de la carte, le rappel du fond précédent avec **F12** et les gestes d’édition restent actifs. Pour déplacer la carte en partant du trait, maintenir **Maj** en glissant. Les déplacements et le zoom effectués en carte seule restent en place au retour. Pour retrouver le champ de recherche, utiliser **Ctrl+K**.

**Maj+A** fait passer les traces et les traits de la couche **Pistes** de 80 % à 50 % d’opacité. Une seconde pression rétablit les 80 %. La commande fonctionne aussi sans GPX ouvert et avec les panneaux affichés. Les hachures d’accès privé et les noms de lieux gardent leur visibilité. Changer de fond ou d’échelle de difficulté conserve l’opacité choisie. Le bouton **Pistes** reste indépendant. Cette aide visuelle ne modifie ni les données ni les exports. **A** conserve sa fonction de rattachement aux chemins.

## Changer le fond de carte

Cliquer sur **Fond** en haut à gauche de la carte ou taper **Ctrl+Alt+F**. Le fond OSM reste disponible à tout moment. **F12** alterne entre les deux derniers fonds de la carte de travail. Si aucune comparaison n’a encore été faite, **F12** appelle le premier fond enregistré.

| Source | Comment l’utiliser |
|---|---|
| OSM Standard | Affiche les cartes OBF hors ligne installées avec **Ctrl+G**. |
| OSM Topographique | Affiche les tuiles Tracestrack en ligne avec l’ombrage et les courbes de niveau. Une clé personnelle est nécessaire. |
| CartoExploreur | **Ajouter un dossier CartoExploreur** référence les CD locaux en une fois. Le lecteur accepte les images `.iso.bz2`, les `.iso` et les dalles `.byo` en France métropolitaine, Corse comprise. |
| Garmin TOPO | **Ajouter un fichier Garmin ou IGN** ouvre un fichier Garmin vectoriel `.img` directement lisible. Le menu reprend le nom de la carte. |
| Cartes IGN en ligne | **SCAN 25** ou **SCAN 100** ouvre le visualiseur officiel centré sur la zone affichée. Une connexion est nécessaire pour cette consultation. |

Le changement de fond conserve la position de la carte, le zoom, le GPX actif, les bornes A et B et l’historique. **Pistes** superpose les indications des cartes OSM. Désactiver ce bouton permet de lire le dessin du fond d’origine. Les hachures des accès privés restent visibles aux niveaux de détail correspondants. **Légende** et **Chemins autorisés** concernent les données OSM, même si la carte affichée est une carte IGN ou Garmin.

L’itinéraire, la recherche locale de lieux et les indications d’accès s’appuient sur les cartes OBF. Les fonds supplémentaires n’ouvrent aucun nouveau droit de passage. Un tracé ancien peut représenter un chemin qui a disparu. Le relief IGN, géré par **Ctrl+Alt+M**, reste indépendant du fond choisi.

### Exercice sur la boucle de Foix

1. Installer l’OBF de l’Ariège avec **Ctrl+G**, puis ouvrir `demonstration/qt/boucle-foix.gpx`.
2. Dans **Détails → Points**, choisir **410** et **697**, puis **C**. Observer l’aller-retour vers P1.
3. Choisir les archives CartoExploreur dans **Fond**, puis la carte Garmin. Appuyer sur **F12** pour comparer les deux représentations sans recadrer. On peut continuer à déplacer P1 ou à tirer le trait.
4. Appuyer sur **F6** puis **S**. L’aperçu en vert est calculé par le moteur OSM. **Échap** rend la sélection. **Ctrl+Z** annule un changement du parcours et laisse le choix du fond intact.

## Utiliser OSM Topographique

1. Ouvrir **Fond** ou **Ctrl+Alt+F**, puis choisir **OSM Topographique · Tracestrack · en ligne**. La même option apparaît dans **Cartes** avec **Ctrl+G**. Double-cliquer sur la ligne ou la sélectionner et appuyer sur **Entrée**.
2. À la première utilisation, cliquer sur **Obtenir une clé sur Tracestrack**. Dans la [console Tracestrack](https://console.tracestrack.com/), choisir **Sign in** pour se connecter ou créer un compte. Pour un essai personnel, consulter l’[offre Intro](https://www.tracestrack.com/). Dans **App Name**, saisir `offroad-qt`. Laisser **Referers** vide. Dans **User Agents**, on peut préciser le préfixe `OffRoadQt/` en respectant les majuscules et la barre finale. Conserver **Raster Map** coché et cliquer sur **Create**.
3. Copier la clé dans le champ masqué d’OffRoad puis cliquer sur **Afficher**. La clé reste en mémoire pendant la session. Avec QtKeychain, cocher **Mémoriser dans le trousseau du bureau** pour la conserver sur ce poste. **Fond → Clé Tracestrack** permet de remplacer ou d’oublier la clé. La variable d’environnement `OFFROAD_TRACESTRACK_KEY` est également acceptée. Ne jamais communiquer une clé personnelle dans un GPX, une capture ou un dépôt partagé.
4. Appuyer sur **F12** pour comparer avec le fond précédent, puis à nouveau pour revenir au relief. Le zoom, les points et les bornes A et B restent en place. **Pistes** permet de consulter les catégories du réseau OSM par-dessus le dessin topographique. **Maj+A** laisse mieux voir les courbes de niveau sous la trace et les pistes.

Les [tuiles Tracestrack](https://www.tracestrack.com/docs/) servent uniquement à l’affichage. La carte OBF locale reste nécessaire pour le calcul, les indications de pistes et les hachures d’accès privé. Les courbes de niveau sont intégrées à l’image. Pour corriger les altitudes du GPX, utiliser **Relief** avec **Ctrl+Alt+M**.

Le service reçoit la clé et les numéros des tuiles visibles, qui situent la zone consultée. Le GPX, les variantes et les notes restent sur le poste. OffRoad attend la fin du déplacement avant de demander les images. Il conserve en mémoire les tuiles récentes pour les comparaisons. Il ne propose aucun téléchargement régional de tuiles Tracestrack. Au démarrage, le dernier fond local est privilégié et **F12** permet de reprendre le fond en ligne. En cas de refus, de quota atteint ou de perte de connexion, **OSM Standard** reprend l’affichage. Le niveau de détail dépend alors des cartes locales.

Cartes © [Tracestrack](https://www.tracestrack.com/terms-of-service/). Données © [contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright), [SRTM](https://viewfinderpanoramas.org/), [GEBCO](https://www.gebco.net/), [SONNY’s LiDAR DTM](https://sonny.4lima.de/), [NASADEM](https://portal.opentopography.org/) et [ESA WorldCover](https://worldcover2021.esa.int/).

## Cartes IGN au 1:25 000 et au 1:100 000

Le fond local CartoExploreur montre des feuilles scannées. Les différents niveaux de détail du CD **IGN_TOP25** représentent la même carte au 1:25 000. Dézoomer ne la transforme pas en une édition au 1:100 000.

Pour comparer avec les séries actuelles, utiliser **Fond → Cartes IGN · 1:25 000 · SCAN 25** ou **1:100 000 · SCAN 100**. OffRoad ouvre la [vue de partage officielle de cartes.gouv.fr](https://cartes.gouv.fr/aide/fr/guides-utilisateur/visualiseur-cartographique/partager-une-carte/). Les deux dénominateurs désignent les séries de cartes. La taille physique à l’écran dépend du zoom et du moniteur.

- Sur un grand écran, la vue apparaît à droite de la carte de travail. Tirer le séparateur pour ajuster les largeurs. Quand la place manque, une fenêtre indépendante s’ouvre.
- **Trace** superpose le GPX actif dans Qt. **Recentrer** reprend la position de la carte de travail. **Suivre**, désactivé au départ, la suit après une pause dans les déplacements.
- Un geste dans le visualiseur officiel passe en consultation libre et masque la superposition pour éviter un décalage. Utiliser **Recentrer** pour retrouver la comparaison.
- La carte de travail reste disponible pour toutes les modifications. Fermer la vue officielle avec sa croix. L’icône d’ouverture permet de consulter la zone dans le navigateur habituel.
- Avec une compilation sans Qt WebEngine, la commande ouvre directement le navigateur habituel. La superposition de la trace est alors uniquement disponible sur le fond local.

**Confidentialité.** L’ouverture du visualiseur envoie au site la série demandée, le centre et le zoom. Le mode **Suivre** actualise ces informations après déplacement. OffRoad dessine la trace dans une couche locale indépendante. Le fichier GPX, ses points et les repères libres ne sont jamais téléversés. La vue intégrée utilise une session temporaire en mémoire.

L’[IGN précise les conditions d’accès des particuliers](https://cartes.gouv.fr/aide/fr/partenaires/ign/generalites-ign/actualites/2026-10-mises-a-jour/). La consultation se fait dans l’explorateur officiel. OffRoad ne récupère pas directement les tuiles des flux privés et ne constitue pas de cache hors ligne des SCAN à partir du site.

## Gérer les fonds hors ligne

Les fichiers restent à leur emplacement. Dans **Fond → Gérer les fonds locaux**, choisir **Relire** si un fichier a changé. **Retirer de la liste** oublie le chemin et conserve la carte sur disque. Un disque absent ou une zone non couverte provoque un retour explicite au fond OSM. Pour voir le détail des cartes locales, se rapprocher de la zone. La vue générale reste en OSM.

L’ouverture d’une collection CartoExploreur ne nécessite aucun montage des CD ni logiciel Windows. À la première consultation d’une archive compressée, le lecteur indexe les positions de ses blocs. Les fois suivantes il lit uniquement les blocs utiles et en contrôle les sommes de contrôle. Quand un bloc isolé est défectueux et que la taille du volume permet de délimiter le trou, le lecteur écarte les données concernées et essaie une résolution intacte. Une mention indique ce repli.

Les chemins des cartes et le dernier fond local choisi sont mémorisés dans `$XDG_DATA_HOME/OffRoadQt/fonds.json`, normalement `~/.local/share/OffRoadQt/fonds.json`. Les petits index reconstruisibles `.orbz` et `.orcd` sont dans `$XDG_CACHE_HOME/OffRoadQt/carto/`, normalement `~/.cache/OffRoadQt/carto/`. Ils ne contiennent pas l’image des cartes. Les fonds ne sont inclus ni dans le GPX ni dans le projet. Sur un autre poste, ajouter les fichiers locaux à la liste.

Les feuilles continentales sont reprojetées depuis le Lambert II étendu, la Corse depuis le Lambert IV. Les coordonnées du GPX ne changent pas. Les archives de Guyane et de La Réunion de cette série utilisent une variante non prise en charge. La prise en charge Garmin concerne les cartes vectorielles IMG ordinaires et les fichiers à dalles GMP lisibles. Le style TYP de la carte est utilisé quand il est présent. Les cartes verrouillées et les cartes marines ne sont pas prises en charge.

## Éditeur de points et de tronçons

Ouvrir une trace et appuyer sur **F11** puis **Ctrl+T**. Pour travailler sur une portion, glisser directement sur le profil d’altitude ou sélectionner les bornes par clic puis **Maj+clic**. **C** cadre la sélection, **F6**, **F7** ou **Maj+F3** choisit le profil et **R** propose un nouvel itinéraire. **F8** permet de chercher une commande par nom, geste ou raccourci.

Le [guide de l’éditeur](edition.md) détaille les opérations sur les points, étapes, tronçons, sections et repères libres, les liaisons mixtes, le filtre GPS, l’analyse et les exports. Il contient un exercice sur la trace d’Ariège. L’espace de travail vise un écran de 1 600 × 1 200 au minimum, de préférence en plein écran.

## Projet et variantes

Lancer `./offroad-qt demonstration/qt/variantes-foix.orqt` pour ouvrir trois parcours avec leurs historiques. **F10** compare les longueurs, le dénivelé, les difficultés connues et les surfaces. Un double-clic change la variante active. **Ctrl+Alt+O** ajoute des GPX superposés. **Ctrl+Maj+D** crée une variante depuis la trace active ou son aperçu.

Pour raccourcir la boucle de référence, sélectionner en VTT les points **410 à 697** puis appuyer sur **S** et **C**. Un clic droit sur une voie l’exclut des calculs à venir. Dans **Points**, tracer un rectangle avec **Ctrl** depuis le fond, ajouter avec **Ctrl+Maj** ou soustraire avec **Ctrl+Alt**. Les intervalles entre les plages restent indépendants. **Ctrl+C** copie les plages et **Ctrl+Maj+V** les ajoute en tronçons distincts.

Ouvrir le [guide des projets et des sélections](atelier.md) avec **Maj+F8**. La fenêtre peut rester ouverte pendant un exercice. **Ctrl+F** y recherche une commande ou un mot. **Ctrl+Alt+P** enregistre le projet et **Ctrl+Maj+P** le rouvre. Le projet peut contenir des chemins de fichiers, des notes et les anciens états des traces. Pour ne transmettre que le parcours actif, utiliser l’export GPX.

## Zoom et affichage

La fenêtre nécessite **OpenGL 3.2 ou supérieur**. Au lancement depuis un terminal, la ligne `OffRoad · OpenGL` indique la version du pilote et le moteur de rendu. Si le contexte graphique ne peut pas être créé, l’application signale l’erreur et quitte avec le code 1.

- Tourner la molette pour zoomer autour du point sous la souris. Plusieurs crans rapprochés ajustent la destination du mouvement en cours. On peut inverser le sens sans attendre la fin du zoom.
- Utiliser les boutons **+** et **−** de la carte ou les mêmes touches au clavier pour zoomer autour du centre. Appuyer sur **F** pour retrouver l’ensemble du parcours.
- Saisir la carte ou la trace pendant le zoom arrête le mouvement à la position visible. Pendant le glissement d’une trace, la molette reste désactivée pour conserver les raccords.

OpenGL réutilise le fond de carte en texture pendant le zoom et le déplacement. Le processeur lit les OBF et prépare les détails en parallèle. Le nouveau fond apparaît en fondu. La trace, les repères et l’échelle suivent la vue à chaque image. Un fond plus large est préparé pour couvrir les bords au dézoom.

## Lire le sens et les niveaux des chemins

Les chevrons blancs suivent le sens du GPX. Ils se rapprochent des croisements et restent orientés sur l’aller et le retour. Le repère **A/B** indique un départ et une arrivée communs. Un tronçon séparé conserve ses propres flèches.

Ouvrir **Légende** sur la carte ou appuyer sur **Ctrl+Maj+L**. Le panneau peut rester ouvert pendant les déplacements. Le menu en haut du panneau choisit l’échelle de couleurs et de tirets. Survoler un chemin pour lire ses caractéristiques et les exclusions du profil actif. **Échap** ferme la légende.

| Lecture de la carte | Indications |
|---|---|
| Pistes et sentiers | La balise [tracktype](https://wiki.openstreetmap.org/wiki/FR:Key:tracktype) décrit la fermeté du sol. G1 correspond à un sol dur et G5 à un terrain meuble. G? signale une piste sans grade exploitable. Les tirets verts signalent un itinéraire VTT. |
| Difficulté VTT | La balise [mtb:scale](https://wiki.openstreetmap.org/wiki/FR:Key:mtb:scale) indique les difficultés techniques à VTT sur le plat ou en descente. Le bouton de carte devient **Niv. VTT**. Cette échelle ne mesure pas la difficulté à moto. |
| État du sol | La balise [smoothness](https://wiki.openstreetmap.org/wiki/Key:smoothness) décrit la régularité de la surface. Les numéros 1 à 8 sont des repères de la légende, de très lisse à impraticable. |
| Randonnée | La balise [sac_scale](https://wiki.openstreetmap.org/wiki/Key:sac_scale) décrit la difficulté à pied. L’affichage distingue la promenade et les classes T1 à T6. |

Le niveau affiché ne change pas les règles de calcul. Les symboles dépendent du zoom et des données disponibles. Un chemin sans cotation reste de difficulté inconnue. Les points d’eau sont indiqués par **E** et les gués ou restrictions signalés par **!**.

## Choisir les chemins autorisés

La colonne de droite affiche **Chemins autorisés**, au-dessus de l’historique. Choisir le profil dans son menu. Un clic sur l’en-tête replie ou déplie le module. Quand la place le permet, les quatre groupes sont visibles ensemble. Sinon, les onglets indiquent combien de catégories sont exclues par groupe. Survoler un libellé pour voir la description et la balise correspondante. **Options → Chemins autorisés** et le bouton de la légende ramènent au même réglage.

| Profil | Raccourci | Usage |
|---|---|---|
| VTT | **F6** | Règles vélo, préférence pour le non-revêtu |
| Moto | **F7** | Moto trail ou enduro selon les cases choisies. Préférence pour les pistes, évitement des autoroutes et péages |
| Rando pédestre | **Maj+F3** | Règles de marche, préférence pour les itinéraires de randonnée |
| À pied / Moto route | **F3** / **F4** | Profils ordinaires de marche et de moto, chacun avec ses propres choix |

**Une seule liste par profil.** Une case cochée permet au moteur d’envisager la catégorie, sous réserve des autres règles. Une case décochée l’exclut, y compris si le pointeur vise précisément le chemin. Les cases du volet s’enregistrent immédiatement. **Tout autoriser** les recoche pour le seul profil actif. Lors de la reprise des anciens réglages, une catégorie réservée aux exceptions reste décochée. Les choix de l’ancien profil Enduro se retrouvent sous **Moto**.

Les quatre groupes se cumulent sur les pistes, sentiers et chemins équestres (`highway=track`, `path`, `bridleway`). Un sentier portant aussi un grade doit satisfaire les deux critères. Les routes ordinaires gardent les règles du véhicule. Une piste G1 peut présenter des passages techniques. Un point d’interrogation désigne une information manquante ou inconnue. Exclure **S?** écarte ainsi beaucoup de chemins qui n’ont jamais été cotés à VTT.

**Exemple en moto trail.** Commencer par décocher G4 et G5, Sentier, Chemin équestre. Examiner les niveaux S3 à S6, les états de sol 5 à 8 et les cotations à pied T2 à T6. Vérifier séparément les catégories inconnues, en particulier **G?**. Pour une sortie enduro, recocher seulement les catégories souhaitées. Les réglages de VTT et de Rando pédestre ne changent pas.

Le calcul initial, les étapes, le glissement, le raccourci, le rattachement au réseau, le dessin routé, les raccords et le recalcul complet emploient ces réglages. Les voies exclues individuellement dans le projet restent écartées. Un GPX existant, un morceau collé ou un trait dessiné à la main ne sont pas modifiés en cochant une case. Les exclusions ne sont pas transmises dans le GPX mobile.

## Adapter toute la trace

**Ctrl+Alt+R** ou **Recalculer toute la trace** adapte le GPX au profil choisi, même en présence d’une sélection. Pour se limiter à la sélection, utiliser **R**. Pour relier les seules étapes du plan, choisir **Recalculer les étapes**.

1. Ouvrir `demonstration/qt/boucle-foix.gpx` avec la carte d’Ariège installée. Appuyer sur **F7** puis régler les chemins souhaités. La trace d’origine reste disponible.
2. Cliquer sur **Recalculer toute la trace**. Le calcul se fait sur le PC. En cas d’échec ou d’annulation, le parcours reste intact.
3. Déplacer **Respect de la forme** et surveiller le kilométrage, son écart en pourcentage et l’écart moyen de forme. La liste sous le curseur permet de consulter directement chaque solution retenue. La carte montre l’original en tirets bleus et la proposition en vert avec des flèches. Seule la proposition remplacera le parcours actif si vous validez.
4. Appuyer sur **C** pour cadrer. Maintenir **Espace** sur la carte pour voir l’original. **F9** ouvre l’analyse de la proposition.
5. Pour comparer une nouvelle sortie avec l’ancienne, choisir **Conserver en variante** ou **Ctrl+Maj+D** puis **F10**. Pour remplacer la trace active, utiliser **Ctrl+Entrée**. **Échap** abandonne l’aperçu. **Ctrl+Z** annule la validation et **Ctrl+S** exporte une copie.

| Curseur | Critère parmi les solutions trouvées |
|---|---|
| **0,5 · Longueur** | Plus petit écart absolu avec la longueur initiale, que le détour soit plus court ou plus long |
| **1 · Équilibre** | Compromis entre les deux écarts, ramenés à des échelles comparables |
| **2 · Forme** | Plus petit écart moyen de forme, quitte à parcourir davantage de kilomètres |

Le réglage ne donne ni un coefficient de distance, ni une limite. Toutes les valeurs conservent les interdictions. Deux positions voisines peuvent choisir la même solution. Quand une seule proposition est trouvée, le curseur est grisé. Un projet conserve l’aperçu choisi. Pour explorer de nouveau l’ensemble des solutions après réouverture, abandonner cet aperçu puis relancer le calcul.

## Boucles et parcours en trèfle

**Créer un circuit.** Dans le plan, placez le départ A et un point B, puis activez **Boucle** avec **Ctrl+L**. B devient le dernier passage avant le retour à A. Ajoutez si besoin d’autres étapes, puis lancez le calcul avec **Ctrl+Entrée**. Désactiver **Boucle** rétablit une arrivée distincte. Pour demander un aller-retour volontaire, laissez **Boucle** désactivée et saisissez A, B puis A.

**Adapter une sortie enregistrée.** Ouvrez le GPX puis utilisez **Ctrl+Alt+R**. Le logiciel applique les mêmes règles à chaque tronçon fermé, quel que soit le réglage de **Respect de la forme**. Pour reconnaître un enregistrement arrêté au même parking, il accepte un écart inférieur à un mètre ou, pour une grande boucle, jusqu’à 5 % de la distance à vol d’oiseau entre le départ et le point le plus éloigné, avec un maximum de 50 m. Le résultat est refermé exactement sur le réseau. Les coupures entre tronçons restent en place.

**Former un huit ou un trèfle.** Un carrefour peut être visité plusieurs fois. Chaque portion de voie entre deux sommets du réseau ne peut être empruntée qu’une fois, même dans l’autre sens. Si un retour emprunte la chaussée opposée d’une même avenue, le moteur privilégie une voie plus éloignée quand il en trouve une. Deux chemins parallèles distincts restent possibles. Pour imposer un centre commun, saisissez à plusieurs reprises les mêmes coordonnées. La suite A, B, A, C en mode **Boucle** demande deux pétales. Un troisième demande A, B, A, C, A, D. Le moteur cherche un carrefour qui offre assez d’entrées et de sorties. Contrôlez les décalages indiqués dans la fiche. Une étape saisie entre plusieurs voies peut aussi être raccordée à une voie voisine, à moins de 30 m du clic, si le premier choix empêche la fermeture.

**Si la boucle est impossible.** Les voies d’un lotissement qui n’a qu’une seule entrée, les impasses et les chemins exclus peuvent empêcher la fermeture. Le routeur essaie de changer les itinéraires déjà trouvés en gardant l’ordre des étapes. En cas d’échec, rapprochez le point concerné d’un carrefour ou essayez une autre étape. Le GPX chargé et l’historique des modifications restent intacts.

**Exemple à ouvrir.** Le fichier [trefle-nimes.gpx](../demonstration/qt/trefle-nimes.gpx) montre trois pétales reliés au même carrefour. L’affichage des flèches permet de retrouver le sens de chaque boucle. Pour voir la carte environnante, installer l’OBF du Gard avec **Ctrl+G**.

**Exemple en ligne de commande.** Sur la carte de Haute-Garonne, l’essai suivant passe trois fois au même carrefour au nord de Toulouse. Le dernier retour est ajouté par `--boucle`. Avec la carte de décembre 2026 et le profil testé, le circuit mesure environ 12 km. Ces coordonnées illustrent le calcul sur carte.

```sh
./offroad-qt -p moto --boucle --info --gpx trefle.gpx \
    43.6471197,1.4391875 43.6513429,1.4473564 \
    43.6471197,1.4391875 43.6374934,1.4441748 \
    43.6471197,1.4391875 43.6465419,1.4291613
```

### Que mesure le logiciel ?

Le routeur teste différentes densités de points de passage et différents coûts d’éloignement du dessin initial. Il compare les deux géométries dans le sens du parcours, à intervalles de distance réguliers, en faisant correspondre les points dans leur ordre. Le résultat en mètres est une estimation moyenne. Un détour ponctuel peut être bien plus important. Le logiciel écarte les propositions moins bonnes sur les deux critères. Cette recherche ne garantit pas l’optimum parmi tous les chemins possibles.

Chaque tronçon GPX conserve sa coupure. Les étapes imposées sont recherchées sur le réseau. Au-delà de 120 étapes intermédiaires dans un tronçon, les points de route importés en masse servent de dessin de référence. Les passages imposés manuellement avec OffRoad restent prioritaires. Les points auxiliaires de calcul ne deviennent pas autant d’étapes obligatoires. Les repères libres sont conservés.

Le départ et l’arrivée de chaque tronçon sont projetés sur le réseau autorisé, à un kilomètre au plus des positions enregistrées. Si la voie la plus proche est isolée, le routeur peut proposer un autre raccord et le signale. Contrôler les décalages affichés. Une boucle fermée doit se refermer. Une liaison qui supprime l’essentiel d’une boucle est rejetée. Un échec sur un tronçon n’est pas comblé par un segment droit. Pour conserver strictement les relevés d’origine hors d’une portion, utiliser les bornes A et B.

## Repérer et contourner un accès privé

Hors glissement, les calculs évitent les accès marqués `access=private`. Pendant un glissement, le moteur peut les emprunter. Les hachures rouges suivent le chemin, le point de passage ou les limites de la surface indiquée dans la carte. Leur largeur le long d’une voie est graphique. Elle n’indique aucune limite de propriété. Les balises peuvent être incomplètes et le tracé proposé ne vaut pas autorisation de passage.

Le bandeau rouge signale le passage privé pendant le geste. Après validation, la fiche du parcours indique la distance privée connue sur les tronçons calculés. Cette indication est disponible à la réouverture d’un GPX si ses segments conservent les attributs d’accès. Une trace GPS brute peut traverser les hachures du fond sans contenir elle-même ces informations.

Pour éviter une portion privée, utiliser **Ctrl+Z** immédiatement ou placer deux bornes sur des voies accessibles avant et après les hachures avec **Ctrl+E**. Lancer **Recalculer la portion**, contrôler la proposition et l’appliquer. Tirer de nouveau la trace permettrait encore au moteur de choisir un accès privé.

## Tirer la trace avec la souris

1. Ouvrir un GPX ou calculer un trajet. Les gestes restent disponibles avec **Détails** ouvert ou replié. Maintenir **Ctrl** pour tirer la ligne même sur un cercle ou un losange.
2. Maintenir le bouton gauche et tirer la ligne vers le chemin souhaité. L’ancien tracé apparaît en orange et la proposition en vert. Le bandeau indique la longueur totale proposée et son écart avec le trajet actuel. Le point vert indique où le moteur rejoint le réseau.
3. Relâcher le bouton. La dernière proposition valide de ce geste s’applique directement. Si le chemin visé est inaccessible, le bandeau signale la conservation du dernier tracé valide. Si aucun passage ne convient, le trajet reste intact.
4. Appuyer sur **Échap** pendant le geste pour l’abandonner, ou sur **Ctrl+Z** après le relâchement pour annuler le glissement complet. **Ctrl+Maj+Z** le rétablit. **Ctrl+S** exporte une copie du GPX.

Le calcul suit le profil et les évitements sélectionnés. Par défaut, la partie recalculée dépend du zoom et du profil. Elle reste entre les étapes voisines et dans le même tronçon de trace. Si une extrémité est à plus de 30 m du réseau, le moteur cherche un meilleur raccord à l’intérieur de cet intervalle. Le bandeau signale **Raccord ajusté**. Les deux petits cercles délimitent la portion réellement modifiée, également visible sur le profil d’altitude.

Un refus de raccord concerne l’extrémité située avant ou après la prise, parfois hors écran. Un message mentionnant le **pointeur** concerne la position de la souris. On peut déplacer de nouveau une étape intermédiaire en saisissant son repère. Pour fixer les deux limites, cliquer sur un point puis faire **Maj+clic** sur un autre. Tirer la ligne dans cet intervalle. Les passages imposés voisins limitent aussi la modification. Le moteur conserve ces bornes à leur emplacement exact.

Cliquer sur un losange **P1**, **P2** ou suivant pour voir les raccords. Survoler **Retirer le passage** pour essayer une liaison sans cette étape. Cliquer ou appuyer sur **Suppr** pour l’adopter. Si des relevés GPS ou des profils différents sont en jeu, contrôler l’aperçu puis valider. **Libérer sans recalcul** retire uniquement la contrainte. Pour retrouver exactement le tracé précédent, utiliser **Ctrl+Z** ou **Rétablir le tracé précédent ici** au clic droit quand l’historique le permet.

Glisser sur le fond ou maintenir **Maj** pour déplacer la carte. Le cadenas de la carte et **Options → Autoriser les glissements sur la trace** protègent des modifications accidentelles. La sélection reste possible. **Ctrl+E** permet de préparer explicitement un détour. Le glissement direct est réactivé au prochain lancement.

## Lire le profil d’altitude

**Min** et **Max** donnent les altitudes extrêmes de tout le parcours validé. Le zoom de la carte, le survol, la sélection de deux bornes ou la consultation de l’historique conservent cette échelle. L’application recalcule les bornes à chaque modification appliquée, annulation, rétablissement ou suppression. Un parcours plat présente un trait horizontal au niveau de son altitude unique.

Les altitudes de la trace sont prioritaires. Si elles manquent, OffRoad consulte les dalles du modèle de terrain IGN à 1 m puis à 5 m, puis cherche le chemin renseigné le plus proche à moins de 30 m dans les cartes OBF locales. **Ctrl+Alt+M** propose de télécharger les dalles de la zone souhaitée ou de reporter les altitudes sur la trace et les plages sélectionnées. Le calcul du relief ne déplace aucun point. Les **pointillés** signalent les estimations. Le survol précise l’origine de la valeur. Un blanc indique une altitude inconnue. Les montées et descentes ne traversent ni les lacunes ni les coupures entre tronçons.

Le symbole **≈** devant le dénivelé indique que le profil utilise des estimations. **Partiel** et **\*** signalent des données encore manquantes. Les estimations d’affichage peuvent être imprécises près de voies superposées ou en pente. Par défaut elles restent à l’écran. La commande **Ctrl+Maj+E** de l’éditeur propose d’inscrire les estimations disponibles dans la copie du parcours.

## Recalculer une portion de trace avec deux bornes

1. Ouvrir un GPX avec **Ctrl+O** ou le déposer sur la fenêtre. Un fichier nommé `.gpw` est également accepté si son contenu est du XML GPX.
2. Cliquer sur **Passages A–B** ou appuyer sur **Ctrl+E**. Si une plage est déjà sélectionnée, le brouillon en reprend les bornes.
3. Cliquer sur le début et la fin à remplacer. La zone devient orange. Pour lever une ambiguïté à un croisement ou sur un aller-retour, utiliser le profil d’altitude. La trace conserve son sens, même si les deux bornes sont choisies en ordre inverse.
4. Si nécessaire, cliquer ensuite sur un chemin pour imposer un passage **P1**, puis un deuxième pour **P2**. Déplacer les repères par glisser-déposer. Les bornes **A** et **B** restent sur la trace. Le clic droit permet de retirer un passage. L’icône de cadrage à droite des kilomètres permet de zoomer sur la portion.
5. Régler les évitements dans **Options**, puis cliquer sur **Recalculer la portion**, ou utiliser **F6** pour le VTT ou **F7** pour la moto. Le tracé vert est une proposition. Le tracé orange montre l’ancien chemin et le bleu indique le reste de la sortie. Maintenir **Voir l’original** pour masquer momentanément le détour. Pour essayer une autre variante, déplacer une borne ou ajouter un passage.
6. Cliquer sur **Appliquer la modification** pour intégrer le détour. **Échap** quitte l’édition sans l’appliquer. Après validation, **Ctrl+Z** restaure la trace précédente et **Ctrl+Maj+Z** rétablit la modification. **Ctrl+S** propose une copie avec le suffixe `-modifie.gpx`. La fenêtre protège le fichier d’origine.

La carte et le profil montrent la trace d’origine pendant la sélection. Le récapitulatif indique la nouvelle distance totale. Les points et les données de mesure hors de la portion sont conservés. Les points de passage liés à l’intérieur de la portion sont remplacés. Les nouveaux points n’ont pas d’heure GPS inventée. Les notes du roadbook restent liées aux repères conservés. Les points libres `wpt` restent indépendants.

Les deux bornes doivent se trouver sur le même tronçon. Un raccord de plus de 30 m entre une borne et le réseau du profil est refusé. Un écart supérieur à 1 m et inférieur ou égal à 30 m est indiqué comme liaison directe hors réseau. Sur une trace enregistrée sans données de routage, la partie conservée reste de géométrie connue et de terrain inconnu. Une durée globale n’est pas donnée pour un routage partiel ou des profils mixtes.

**Recalculer les étapes** relance le moteur sur toutes les étapes du plan. Cette commande peut remplacer les chemins empruntés entre le départ et l’arrivée. En déplaçant une étape du plan général, la trace importée reste visible et l’export attend le recalcul ou l’annulation de la modification.

## Retrouver ou retirer une modification

**Historique** ou **Ctrl+H** ouvre le panneau. Le menu du haut permet de retrouver chaque parcours ouvert dans cette fenêtre. L’historique reste en mémoire pendant la session, y compris si l’on quitte l’édition, exporte le GPX ou ouvre un autre parcours. Utiliser **Ctrl+Alt+P** pour conserver les historiques et les brouillons dans un projet, ou **Ctrl+S** pour exporter le tracé validé.

- Les numéros **M1**, **M2**… indiquent l’ordre des modifications. Le badge vert désigne l’état courant. Une ligne en retrait dépend de celle qui la précède dans la branche. Une retouche liée à plusieurs autres figure une seule fois dans l’arbre. Son infobulle précise tous ses parents.
- Un clic sélectionne une ligne. Pour une portion encore visible, la carte et le profil d’altitude la surlignent hors édition. **Voir sur la carte** la cadre. Les retouches qui seraient supprimées avec elle sont signalées en orange dans la liste.
- **Revenir ici**, un double-clic ou **Entrée** rétablit l’état choisi. Les opérations suivantes restent grisées et rétablissables. Valider une nouvelle modification à partir de cet état remplace cette suite.
- **Supprimer** ou **Suppr** retire la modification choisie et toutes celles qui en dépendent. Si plusieurs lignes sont concernées, une confirmation en donne la liste. **Ctrl+Z** annule la suppression entière en une fois. **Ctrl+Y** ou **Ctrl+Maj+Z** la rétablit.

Par exemple, **M1** contourne un gué et **M2** déplace le tracé près de l’arrivée. **M3** corrige le détour de **M1**. Supprimer **M1** retire aussi **M3** et conserve **M2**. OffRoad réutilise la géométrie validée de **M2**, même si le profil ou les préférences ont changé depuis.

Les dépendances suivent les portions de la trace et les repères modifiés. Deux passages qui se croisent sur la carte peuvent rester indépendants. Une modification qui réutilise une portion créée par une autre lui est rattachée. Un recalcul complet, une inversion ou une transformation du plan en boucle concerne tout le parcours.

Pendant l’édition, **Ctrl+Z** annule d’abord le geste, l’aperçu ou la dernière modification des bornes et passages. **Fermer le brouillon** suspend le brouillon. **Ctrl+E** ou **Reprendre le brouillon** permet de le retrouver. **Abandonner le brouillon** abandonne le brouillon en conservant les retouches validées. Un glissement appliqué au relâchement du bouton forme une seule entrée dans l’historique.

## Préparer une sortie

1. Rechercher une commune, un point d’intérêt, une adresse ou des coordonnées avec **Ctrl+K**. Essayer `Foix`, `Col de Port`, `Lac du Salagou`, `10 rue de Metz, Toulouse` ou `42.963, 1.606`. Valider par Entrée. Cliquer sur le repère **+** pour ajouter le lieu à l’itinéraire.
2. Sur la carte, cliquer pour poser le départ **A**, puis l’arrivée **B**. Une fois le parcours calculé, la carte indique le départ **D**, la fin **F** et les passages **P1**, **P2**… Les deux lettres A et B désignent alors les limites de sélection. Avant le calcul, les clics suivants ajoutent les étapes avant B. Le clic droit permet de choisir explicitement le rôle d’un point, de copier ses coordonnées ou d’ajouter un favori. Glisser un repère pour le déplacer. Cliquer sur sa ligne à gauche pour le remplacer par une recherche ou par un clic sur la carte.
3. Activer **Boucle** pour revenir au départ. L’arrivée déjà placée devient la dernière étape. Désactiver la boucle rétablit l’arrivée. Le retour doit emprunter des tronçons différents. Une intersection commune permet de former plusieurs boucles.
4. Choisir le profil, ouvrir **Options** pour les évitements et cliquer sur **Calculer l’itinéraire**. F6 et F7 sélectionnent le profil et lancent le calcul si deux points au moins sont présents. Toute modification du plan désactive l’export du résultat précédent.
5. Contrôler le tracé bleu. Une liaison en pointillés entre un repère et la voie indique un écart de position. Les écarts supérieurs à 30 m sont signalés. Ces liaisons ne font pas partie du trajet exporté. Rapprocher le repère du chemin souhaité si nécessaire.
6. Survoler le graphique pour situer le point sur la carte et lire l’altitude et le revêtement. Un clic sur le profil désigne un relevé GPS. Glisser sur le profil sélectionne une plage. Cliquer sur une consigne recentre la carte. La touche **F** recadre l’ensemble.
7. Utiliser **Exporter GPX** pour le téléphone. Ouvrir **Roadbook** pour annoter la colonne **Notes**, exporter en PDF A4 ou imprimer. Les notes sont conservées dans le projet et sur le roadbook imprimé. Enregistrer le projet pour les modifier plus tard ou exporter le PDF pour conserver le document.

Le bouton à gauche de **Légende** désactive ou réactive l’affichage des niveaux. Ouvrir la légende le réactive. Des indications d’accès et de revêtement s’ajoutent aux niveaux de zoom élevés si les données sont présentes.

| Commande | Fonction |
|---|---|
| F11 | Plein écran de l’application avec ses volets |
| Maj+F11 | Carte seule sur tout l’écran, puis retour à l’interface. Échap permet aussi de quitter cette vue. |
| Ctrl+Alt+F | Choisir le fond ou comparer avec les séries IGN |
| F12 | Alterner entre les deux derniers fonds de la carte de travail |
| Maj+A | Opacité des traces et des pistes à 80 % ou 50 % |
| Ctrl+T / F8 | Déplier ou replier Détails / chercher une commande |
| Maj+F8 | Consulter le guide sans quitter la carte |
| S / R / A | Raccourcir, recalculer ou rattacher les portions sélectionnées |
| U | Basculer l’outil de sélection rectangulaire |
| Ctrl+C / Ctrl+X / Ctrl+V | Copier, couper ou coller les portions |
| Ctrl+Maj+V | Coller en tronçons distincts |
| Ctrl+Alt+O / Maj+F | Superposer des GPX / cadrer les parcours visibles |
| F10 / Ctrl+Maj+D | Comparer / dupliquer le parcours ou l’aperçu en variante |
| Ctrl+Alt+B | Gérer les voies exclues du projet |
| Ctrl+Alt+C | Changer la couleur de la trace selon les données |
| Ctrl+Alt+M | Télécharger et appliquer le relief IGN |
| Ctrl+Alt+P / Ctrl+Maj+P | Enregistrer / ouvrir un projet |
| F1 à F5 | Voiture, vélo, marche, moto route et poids lourd hors éditeur de points |
| F2 | Propriétés du point ou du repère dans l’éditeur |
| F6 / F7 | VTT / Moto (trail et enduro) |
| Maj+F3 | Rando pédestre |
| Ctrl+Alt+R | Recalculer toute la trace |
| Ctrl+E / Échap | Passages A–B / abandonner le geste ou libérer les bornes |
| Ctrl+H | Afficher ou masquer l’historique de la session |
| Ctrl+Z | Annuler, y compris après avoir quitté l’édition |
| Ctrl+Maj+Z ou Ctrl+Y | Rétablir |
| Ctrl+Entrée | Calculer ou arrêter le calcul. Dans l’éditeur, valider le dessin ou l’aperçu |
| Ctrl+L | Basculer la boucle |
| Ctrl+Maj+L | Afficher ou masquer la légende des chemins |
| Ctrl+K ou Ctrl+F | Saisir un lieu, une adresse ou des coordonnées |
| Maj+Entrée dans le champ | Recherche mondiale sur OpenStreetMap |
| Ctrl+G | Fonds pour le lieu recherché, cartes locales et téléchargement des cartes d’Occitanie |
| Ctrl+O / Ctrl+S | Ouvrir / exporter un GPX |
| Ctrl+Maj+S | Exporter sans les consignes de guidage |
| Ctrl+B ou Ctrl+P | Roadbook, PDF et impression |
| Ctrl+Q | Fermer |

On peut déposer un GPX, un lot de GPX ou un seul projet sur la fenêtre. Un GPX importé puis réexporté sans recalcul conserve ses octets et ses extensions. Les tronçons séparés restent séparés et les points libres ne sont pas projetés sur la trace. Un fichier contenant seulement des points de route donne des distances à vol d’oiseau. Le lecteur accepte les GPX jusqu’à 32 Mio.

## Cartes et transfert sur un second poste

Les cartes sont extérieures à l’application. Copier les fichiers `*.obf` du dossier `~/.OffRoad/maps/` de la machine d’origine dans le même dossier sur le second poste. Conserver un seul exemplaire de chaque département. Si les deux fonds mondiaux sont présents, le fond complet est utilisé en priorité. Les noms avec et sans suffixe `_2` sont reconnus.

Dans **Cartes** avec **Ctrl+G**, utiliser **Dossier** pour sélectionner un autre jeu d’OBF, **Actualiser** après une copie et **Afficher** pour cadrer une carte. Les fichiers ZIP régionaux standard d’OsmAnd et le fond mondial allégé peuvent être ajoutés avec **ZIP**. Cocher les cartes manquantes et cliquer sur **Télécharger** pour demander les fichiers à OsmAnd. Une connexion sert aux téléchargements de cartes et de relief demandés par l’utilisateur. Le lecteur accepte les archives ZIP ordinaires, stockées ou compressées par Deflate, jusqu’à 1 Gio. Il contrôle la taille, le CRC et les index OBF avant de rendre le fichier visible. Il conserve les cartes existantes.

Pour transférer le [relief IGN](https://www.data.gouv.fr/datasets/rge-alti-r), copier également les dalles du dossier indiqué dans **Relief**, en général `~/.local/share/OffRoadQt/relief`. Le projet et les GPX restent lisibles sans ces dalles. Les valeurs d’altitude déjà inscrites sont conservées.

La construction a été vérifiée sur Kubuntu 26.04 x86_64 avec les bibliothèques dynamiques de Qt 6.10.2, dont Qt OpenGL Widgets, ainsi qu’OpenGL et EGL. Si le binaire ne s’ouvre pas sur un autre système, reconstruire avec les sources incluses. Qt choisit son intégration de bureau habituelle, y compris Wayland si le greffon est installé.

## Exemples en ligne de commande

La commande `--fond` choisit un fond local pour cette ouverture ou une capture. La valeur `osm` force le fond OBF. L’option `--ajouter-fond`, répétable, enregistre les sources dans la liste sans ouvrir de fenêtre. Remplacer les chemins d’exemple par ceux des cartes dont vous disposez.

```sh
./offroad-qt --ajouter-fond "/chemin/vers/mes-CD" --ajouter-fond "/chemin/vers/carte.img"
./offroad-qt --fond "/chemin/vers/mes-CD" demonstration/qt/boucle-foix.gpx
./offroad-qt --fond osm --capture carte-osm.png --taille 1600x1200 demonstration/vtt-ariege.gpx
```

Les coordonnées se donnent dans l’ordre latitude, longitude. Les commandes de production d’un GPX ou d’un PDF n’ouvrent pas la fenêtre et refusent les fichiers de destination existants. Les commandes `--info`, `--gpx` et `--pdf` seules fonctionnent sans contexte graphique. L’option `--capture` utilise le même rendu de texture OpenGL, sur une surface EGL hors écran.

```sh
./offroad-qt --help
./offroad-qt -p vtt --sans-gues 42.963,1.606 42.918,1.582
./offroad-qt -p moto --gpx sortie.gpx --pdf sortie.pdf 43.6541,3.333 43.6628,3.379
./offroad-qt --pdf roadbook.pdf demonstration/vtt-ariege.gpx
./offroad-qt --info --boucle -p vtt 43.6109,1.4532 43.5939,1.4447 43.5820,1.4352
./offroad-qt --capture carte.png --taille 1440x920 --position 43.6015,1.444,14
```

`--carte fichier.obf` est répétable et limite les cartes ouvertes. `--dossier chemin` indique un répertoire pour cette exécution. `--info` produit du JSON en mètres et secondes. Avec des latitudes négatives, séparer les options des coordonnées par `--`.

L’option `--portion` indique les deux distances cumulées en kilomètres depuis le départ. On peut ajouter plusieurs `--passage latitude,longitude`. Sans fichier de sortie, la commande ouvre l’aperçu à valider dans la fenêtre. Avec `--gpx` ou `--pdf`, elle produit directement le parcours complet modifié.

```sh
./offroad-qt -p vtt --sans-gues --portion 1.76:4.12 demonstration/vtt-ariege.gpx
./offroad-qt -p moto --portion 1.14:9.72 --passage 43.67,3.319 --gpx variante.gpx demonstration/enduro-herault.gpx
```

Avec `--adapter`, fournir un seul GPX et au moins une des options `--info`, `--gpx` ou `--pdf`. Le niveau accepte un point ou une virgule. Les catégories mémorisées pour chaque profil s’appliquent également en ligne de commande. `--info` ajoute les distances d’origine, les écarts et le nombre de propositions à l’objet `adaptation`. Le nom `enduro` reste accepté comme alias de `moto` et comme identifiant historique dans le JSON et les anciens projets.

```sh
./offroad-qt -p moto --adapter 1 --info --gpx foix-moto.gpx demonstration/qt/boucle-foix.gpx
./offroad-qt -p rando --adapter 0,5 --info demonstration/qt/boucle-foix.gpx
```

## Fonctionnement et limites

- Le lecteur C++ décode les index OBF v2 des cartes standard. Il utilise les index vectoriels, d’adresses, de lieux et de routage. Le rendu et les libellés sont propres à cette application. Le catalogue intégré porte sur les treize départements d’Occitanie et le fond allégé. La recherche d’un lieu utilise aussi le catalogue mondial disponible en ligne.
- Le calcul natif utilise A* sur les arcs orientés du réseau, avec points de passage projetés, voies à sens unique, obstacles et restrictions de virage. Les paramètres pertinents de `resources/routing/routing.xml` sont intégrés au binaire. Les modes VTT et Moto emploient respectivement les règles du vélo et de la moto. L’option d’évitement des gués traite les voies et les nœuds. Le profil poids lourd ne propose pas de saisir les dimensions ou la charge.
- La recherche est limitée à 1 km pour le raccord d’un point. Une recherche de trajet dépassant six millions de sommets chargés s’arrête avec un message. Pour les grandes traversées privilégier des parcours plus courts. Un point intermédiaire réutilise la même position pour les deux tronçons voisins.
- Les tracés, estimations, consignes, nombres de segments ou dénivelés peuvent différer d’OsmAnd. Les restrictions calendaires ou conditionnelles, le trafic, les mises à jour en direct, les voies de présélection et le guidage vocal ne sont pas gérés comme dans l’application mobile. La durée tient compte des vitesses du profil, des obstacles et de la montée pour le vélo et la marche. Le dénivelé brut reste approximatif et peut être partiel.
- Les exports calculés utilisent GPX 1.1 avec les extensions OsmAndRouterV2, les points de passage, les types de voie et les manœuvres. Les profils mobiles du VTT, de la moto et de la randonnée sont respectivement `bicycle`, `motorcycle` et `pedestrian`. Une relecture native contrôle la structure. L’ouverture sur un téléphone reste à vérifier.
- Pour toute sortie moto, contrôler l’ouverture des voies, les arrêtés locaux et la signalisation sur place. L’absence de restriction dans les données ne vaut pas autorisation. Les traces d’essai n’ont pas été reconnues sur le terrain.

## Construction indépendante

Le paquet facultatif `qtkeychain-qt6-dev` ajoute la mémorisation de la clé Tracestrack dans le trousseau du bureau. Sans ce paquet, la saisie pour la session reste disponible.

Pour les archives CartoExploreur compressées, la bibliothèque `libbz2` est chargée au moment de la lecture. Le programme `bzip2` sert au test des archives synthétiques. Le comparateur IGN intégré se compile avec `qt6-webengine-dev`. Sans ce module, le comparateur s’ouvre dans le navigateur habituel. Pour choisir ce comportement à la compilation, ajouter `-DOFFROAD_IGN_VIEWER=OFF` à la commande CMake. Le lecteur de cartes Garmin est fourni dans les sources.

Les sources nécessitent un compilateur C++20, CMake 3.21 ou plus récent, les en-têtes Boost 1.74 ou ultérieurs, Qt 6.4 ou supérieur (Core, Gui, Widgets, OpenGL, OpenGLWidgets, Network, Xml, Concurrent et PrintSupport), les en-têtes OpenGL, EGL et zlib et le fichier de profils fourni. Les tests emploient Qt Test. Le test d’archive utilise la commande `zip` si elle est présente. La vérification du lanceur peut utiliser `desktop-file-validate`. Sous Kubuntu, les paquets utiles comprennent `build-essential`, `cmake`, `libboost-dev`, `qt6-base-dev`, `libgl-dev`, `libopengl-dev`, `libegl-dev`, `libqt6openglwidgets6`, `libqt6xml6`, `zlib1g-dev`, `libqt6svg6` pour les pictogrammes, `qt6-wayland` et `qt6-translations-l10n`.

Depuis la racine de l’ensemble des sources ou du paquet extrait, exécuter les commandes suivantes.

```sh
cmake -S qt -B qt/build -DCMAKE_BUILD_TYPE=Release
cmake --build qt/build --parallel 6
ctest --test-dir qt/build --output-on-failure
./qt/build/offroad-qt
```

Les tests d’interface utilisent le greffon Qt hors écran et un contexte OpenGL sur EGL. Le test `texture-opengl` vérifie les pixels lus dans ce contexte, le filtrage, le fondu et la réutilisation des textures. Les tests de terrain nécessitent les OBF dans `~/.OffRoad/maps/` et indiquent les cas ignorés s’ils manquent. Pour connaître les résultats détaillés, utiliser `QT_QPA_PLATFORM=offscreen ./qt/build/offroad-tests`, `QT_QPA_PLATFORM=offscreen ./qt/build/offroad-testedit`, `QT_QPA_PLATFORM=offscreen ./qt/build/offroad-testworkshop` et `QT_QPA_PLATFORM=offscreen ./qt/build/offroad-testcircuits`. Dans le dossier de développement, `make qt`, `make test-qt` et `make paquet-qt` construisent respectivement le binaire, les tests et l’archive portable.

### Méthode de recherche des boucles

Le moteur construit le réseau local admis par le profil et les exclusions. [Boost.Graph](https://www.boost.org/doc/libs/develop/libs/graph/doc/html/graph/algorithms/connected_components/biconnected_components.html) permet d’identifier les composantes fortement connexes et les ponts du graphe. Un pont est ici une liaison dont la suppression sépare le réseau. Son franchissement imposerait de le reprendre pour rentrer. Les cycles partageant un carrefour restent liés.

Le calcul A* conserve le sens des voies et les restrictions de virage. La stratégie emprunte à [GraphHopper](https://github.com/graphhopper/graphhopper/blob/master/core/src/main/java/com/graphhopper/routing/RoundTripRouting.java) la mémorisation des voies parcourues et aux [travaux de Lewis et Corcoran](https://link.springer.com/article/10.1007/s42979-024-03223-3) la recherche de circuits qui évitent les branches en aller-retour. Si un trajet occupe une voie nécessaire au suivant, un calcul intermédiaire repère le conflit. Une pénalité croissante incite le premier trajet à libérer cette voie, selon le principe de [PathFinder de McMurchie et Ebeling](https://janders.eecg.utoronto.ca/1387_2015/readings/pathfinder.pdf). Un résultat qui répète un tronçon est rejeté.

La première recherche tient aussi compte de la [proximité géographique entre portions, étudiée par Stroobant et ses collègues](https://backoffice.biblio.ugent.be/download/8587717/8587719). Dans OffRoad, une pénalité s’applique aux segments voisins d’une liaison déjà calculée, orientés presque en sens inverse et distants de moins de 23 m. La contrainte peut être relâchée entre deux voies distinctes. La réutilisation d’une même arête reste interdite.

La recherche est bornée. Elle examine le rectangle du parcours avec une marge de 2,75 à 8 km selon son étendue, dans la limite de 2,4 millions d’arcs orientés. Un échec indique que le moteur n’a trouvé aucune solution dans les essais effectués. Un circuit passant plus loin ou par d’autres étapes peut exister. Les chemins retenus dépendent des données OSM installées.

## Provenance

Les sources propres à OffRoad Qt sont sous [GPL v3 ou ultérieure](COPYING). Le [lecteur IMG de GPXSee](vendor/gpxsee/README.md) est distribué sous GPL version 3 uniquement. L’ensemble lié à ce lecteur est distribué sous GPL version 3. Le format OBF, le routage et les extensions GPX ont été étudiés à partir des sources d’[OsmAnd](https://github.com/osmandapp/OsmAnd/tree/02a7329f9e5ca6a490f45dca4f35a11c72f0b84f/OsmAnd-java), notamment `BinaryMapIndexReader`, les adaptateurs de lecture, `GeneralRouter`, `RouteResultPreparation`, `RouteDataResources` et `RouteSegmentResult`. Les [profils de routage](../resources/routing/routing.xml) viennent du dépôt OsmAnd-resources à la révision `1e2d2069fca91186238640fccea403053d1c4d40`. Voir sa [licence](../resources/LICENSE). Les données des démonstrations viennent des [contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright).
