# OffRoad Qt

Cette application C++20 et Qt 6 prépare une sortie hors ligne à partir des cartes vectorielles OsmAnd. Elle ouvre les OBF, dessine la carte, cherche des lieux, calcule les itinéraires et écrit les GPX et les roadbooks en PDF. Tout cela fonctionne sans Java, sans Android et sans Python.

## Démarrer

Depuis la racine du dossier, exécuter `./offroad-qt`. Le premier affichage est centré sur Toulouse. L’application utilise les cartes présentes dans `~/.OffRoad/maps/`. Elle lit les cartes sans les modifier et enregistre ses préférences et ses favoris séparément, dans `$XDG_CONFIG_HOME/OffRoadQt/planner.ini` ou `~/.config/OffRoadQt/planner.ini`.

Pour ajouter **OffRoad Qt — VTT et enduro** au menu KDE, placer le dossier à son emplacement définitif puis exécuter `./offroad-qt --installer`. Le lanceur pointe vers l’exécutable de ce dossier. Relancer cette commande après un déplacement. Elle utilise le répertoire de données XDG du compte courant et conserve les associations de fichiers GPX. Aucun droit administrateur n’est requis.

## Zoom et affichage

La fenêtre nécessite **OpenGL 3.2 ou supérieur**. Au lancement depuis un terminal, la ligne `OffRoad · OpenGL` indique la version du pilote et le moteur de rendu. Si le contexte graphique ne peut pas être créé, l’application signale l’erreur et quitte avec le code 1.

- Tourner la molette pour zoomer autour du point sous la souris. Plusieurs crans rapprochés ajustent la destination du mouvement en cours. On peut inverser le sens sans attendre la fin du zoom.
- Utiliser les boutons **+** et **−** de la carte ou les mêmes touches au clavier pour zoomer autour du centre. Appuyer sur **F** pour retrouver l’ensemble du parcours.
- Saisir la carte ou la trace pendant le zoom arrête le mouvement à la position visible. Pendant le glissement d’une trace, la molette reste désactivée pour conserver les raccords.

OpenGL réutilise le fond de carte en texture pendant le zoom et le déplacement. Le processeur lit les OBF et prépare les détails en parallèle. Le nouveau fond apparaît en fondu. La trace, les repères et l’échelle suivent la vue à chaque image. Un fond plus large est préparé pour couvrir les bords au dézoom.

## Lire le sens et les niveaux des chemins

Les chevrons blancs suivent le sens du GPX. Ils se rapprochent des croisements et restent orientés sur l’aller et le retour. Le repère **A/B** indique un départ et une arrivée communs. Un tronçon séparé conserve ses propres flèches.

Ouvrir **Légende** sur la carte ou appuyer sur **Ctrl+Maj+L**. Le panneau peut rester ouvert pendant les déplacements. Le menu en haut du panneau choisit l’échelle de couleurs et de tirets. Survoler un chemin pour lire ses caractéristiques et les éventuelles exclusions ou exceptions du profil actif. **Échap** ferme la légende.

| Lecture de la carte | Indications |
|---|---|
| Pistes et sentiers | La balise [tracktype](https://wiki.openstreetmap.org/wiki/FR:Key:tracktype) décrit la fermeté du sol. G1 correspond à un sol dur et G5 à un terrain meuble. G? signale une piste sans grade exploitable. Les tirets verts signalent un itinéraire VTT. |
| Difficulté VTT | La balise [mtb:scale](https://wiki.openstreetmap.org/wiki/FR:Key:mtb:scale) indique les difficultés techniques à VTT sur le plat ou en descente. Le bouton de carte devient **Niv. VTT**. Cette échelle ne mesure pas la difficulté à moto. |
| État du sol | La balise [smoothness](https://wiki.openstreetmap.org/wiki/Key:smoothness) décrit la régularité de la surface. Les numéros 1 à 8 sont des repères de la légende, de très lisse à impraticable. |
| Randonnée | La balise [sac_scale](https://wiki.openstreetmap.org/wiki/Key:sac_scale) décrit la difficulté à pied. L’affichage distingue la promenade et les classes T1 à T6. |

Le niveau affiché ne change pas les règles de calcul. Les symboles dépendent du zoom et des données disponibles. Un chemin sans cotation reste de difficulté inconnue. Les points d’eau sont indiqués par **E** et les gués ou restrictions signalés par **!**.

## Choisir les chemins autorisés

Sélectionner le profil voulu puis ouvrir **Options → Chemins autorisés…** ou utiliser le bouton au pied de la légende. Les réglages sont conservés séparément pour chaque profil, y compris le VTT et l’enduro moto.

| Choix pour une ligne | Calcul complet ou recalcul entre deux bornes | Détour en tirant la trace |
|---|---|---|
| Général | Admis | Admis |
| Exception | Écarté | Admis pour la portion modifiée |
| Aucune case | Écarté | Écarté sauf si on pointe directement le chemin |

Les deux cases sont exclusives. Par exemple, si G4 est en **Exception** et G5 sans case cochée, le glissement peut emprunter des G4 pour rejoindre le chemin visé. Pour emprunter une G5, la viser directement avec le pointeur. Cliquer sur **Enregistrer**. Le tracé courant reste visible. Une proposition de recalcul non validée est retirée pour éviter d’appliquer des règles périmées.

Les quatre filtres se cumulent sur les pistes, sentiers et chemins équestres (`highway=track`, `path`, `bridleway`). Un sentier portant aussi un grade doit satisfaire les deux critères. Les lignes sans cotation permettent de choisir quoi faire si une balise manque. Les routes ordinaires gardent les règles du véhicule.

Pendant le glissement, la voie sous le pointeur est prioritaire, même si sa difficulté est normalement écartée. Si les raccords exigent de prendre d’autres tronçons de cette classe, le moteur peut les emprunter dans la portion modifiée. Le bandeau indique **Catégorie à vérifier** avec les classes concernées. Ces choix sont locaux au geste. **Ctrl+Z** annule le détour. **Réinitialiser** puis **Enregistrer** rétablit les choix de départ du profil, toutes les classes en **Général**.

Les sens uniques, les interdictions du véhicule et les évitements sélectionnés, tels que les gués, restent actifs. Les réglages sont propres au planificateur et ne sont pas transmis à OsmAnd dans le GPX.

## Repérer et contourner un accès privé

Hors glissement, les calculs évitent les accès marqués `access=private`. Pendant un glissement, le moteur peut les emprunter. Les hachures rouges suivent le chemin, le point de passage ou les limites de la surface indiquée dans la carte. Leur largeur le long d’une voie est graphique. Elle n’indique aucune limite de propriété. Les balises peuvent être incomplètes et le tracé proposé ne vaut pas autorisation de passage.

Le bandeau rouge signale le passage privé pendant le geste. Après validation, la fiche du parcours indique la distance privée connue sur les tronçons calculés. Cette indication est disponible à la réouverture d’un GPX si ses segments conservent les attributs d’accès. Une trace GPS brute peut traverser les hachures du fond sans contenir elle-même ces informations.

Pour éviter une portion privée, utiliser **Ctrl+Z** immédiatement ou placer deux bornes sur des voies accessibles avant et après les hachures avec **Ctrl+E**. Lancer **Recalculer la portion**, contrôler la proposition et l’appliquer. Tirer de nouveau la trace permettrait encore au moteur de choisir un accès privé.

## Tirer la trace avec la souris

1. Ouvrir un GPX ou calculer un trajet. Placer la souris sur le trait jusqu’à l’apparition d’un petit cercle.
2. Maintenir le bouton gauche et tirer la ligne vers le chemin souhaité. L’ancien tracé apparaît en orange et la proposition en vert. Le bandeau indique la longueur totale proposée et son écart avec le trajet actuel. Le point vert indique où le moteur rejoint le réseau.
3. Relâcher le bouton. La dernière proposition valide de ce geste s’applique directement. Si le chemin visé est inaccessible, le bandeau signale la conservation du dernier tracé valide. Si aucun passage ne convient, le trajet reste intact.
4. Appuyer sur **Échap** pendant le geste pour l’abandonner, ou sur **Ctrl+Z** après le relâchement pour annuler le glissement complet. **Ctrl+Maj+Z** le rétablit. **Ctrl+S** exporte une copie du GPX.

Le calcul suit le profil et les évitements sélectionnés. Par défaut, la partie recalculée dépend du zoom et du profil. Elle reste entre les étapes voisines et dans le même tronçon de trace. Si une extrémité est à plus de 30 m du réseau, le moteur cherche un meilleur raccord à l’intérieur de cet intervalle. Le bandeau signale **Raccord ajusté**. Les deux petits cercles délimitent la portion réellement modifiée, également visible sur le profil d’altitude.

Un refus de raccord concerne l’extrémité située avant ou après la prise, parfois hors écran. Un message mentionnant le **pointeur** concerne la position de la souris. On peut déplacer de nouveau une étape intermédiaire en saisissant son repère. Pour fixer les deux raccords, utiliser **Modifier une portion**, placer les bornes, puis tirer la ligne à l’intérieur de cet intervalle. Le moteur conserve ces bornes à leur emplacement exact.

Pour déplacer la carte, glisser en dehors du tracé ou maintenir **Maj** au départ du glissement. Décocher **Options → Recalculer en glissant la trace hors édition** suspend le geste jusqu’à la fermeture de la fenêtre. **Ctrl+E** permet toujours de tirer la trace en mode édition. Le glissement direct est réactivé à chaque lancement, même si une ancienne version avait mémorisé sa désactivation.

## Lire le profil d’altitude

**Min** et **Max** donnent les altitudes extrêmes de tout le parcours validé. Le zoom de la carte, le survol, la sélection de deux bornes ou la consultation de l’historique conservent cette échelle. L’application recalcule les bornes à chaque modification appliquée, annulation, rétablissement ou suppression. Un parcours plat présente un trait horizontal au niveau de son altitude unique.

Les altitudes de la trace sont prioritaires. Si elles manquent, OffRoad cherche le chemin renseigné le plus proche à moins de 30 m dans les cartes OBF locales. Les **pointillés** signalent les estimations. Le survol précise l’origine de la valeur. Un blanc indique une altitude inconnue. Les montées et descentes ne traversent ni les lacunes ni les coupures entre tronçons.

Le symbole **≈** devant le dénivelé indique que le profil utilise des estimations. **Partiel** et **\*** signalent des données encore manquantes. Les estimations d’affichage peuvent être imprécises près de voies superposées ou en pente. Elles restent à l’écran et ne sont pas ajoutées au GPX ni au roadbook PDF.

## Recalculer une portion de trace avec deux bornes

1. Ouvrir un GPX avec **Ctrl+O** ou le déposer sur la fenêtre. Un fichier nommé `.gpw` est également accepté si son contenu est du XML GPX.
2. Cliquer sur **Modifier une portion** ou appuyer sur **Ctrl+E**. Un clic directement sur la ligne bleue peut aussi poser la première borne.
3. Cliquer sur le début et la fin à remplacer. La zone devient orange. Pour lever une ambiguïté à un croisement ou sur un aller-retour, utiliser le profil d’altitude. La trace conserve son sens, même si les deux bornes sont choisies en ordre inverse.
4. Si nécessaire, cliquer ensuite sur un chemin pour imposer un passage **P1**, puis un deuxième pour **P2**. Déplacer les repères par glisser-déposer. Les bornes **1** et **2** restent sur la trace. Le clic droit permet de retirer un passage. L’icône de cadrage à droite des kilomètres permet de zoomer sur la portion.
5. Régler les évitements dans **Options**, puis cliquer sur **Recalculer la portion**, ou utiliser **F6** pour le VTT ou **F7** pour l’enduro moto. Le tracé vert est une proposition. Le tracé orange montre l’ancien chemin et le bleu indique le reste de la sortie. Maintenir **Voir l’original** pour masquer momentanément le détour. Pour essayer une autre variante, déplacer une borne ou ajouter un passage.
6. Cliquer sur **Appliquer la modification** pour intégrer le détour. **Échap** quitte l’édition sans l’appliquer. Après validation, **Ctrl+Z** restaure la trace précédente et **Ctrl+Maj+Z** rétablit la modification. **Ctrl+S** propose une copie avec le suffixe `-modifie.gpx`. La fenêtre protège le fichier d’origine.

La carte et le profil montrent la trace d’origine pendant la sélection. Le récapitulatif indique la nouvelle distance totale. Les points et les données de mesure hors de la portion sont conservés. Les points de passage liés à l’intérieur de la portion sont remplacés. Les nouveaux points n’ont pas d’heure GPS inventée. Les notes du roadbook restent liées aux repères conservés. Les points libres `wpt` restent indépendants.

Les deux bornes doivent se trouver sur le même tronçon. Un raccord de plus de 30 m entre une borne et le réseau du profil est refusé. Un écart supérieur à 1 m et inférieur ou égal à 30 m est indiqué comme liaison directe hors réseau. Sur une trace enregistrée sans données de routage, la partie conservée reste de géométrie connue et de terrain inconnu. Une durée globale n’est pas donnée pour un routage partiel ou des profils mixtes.

**Recalculer tout** relance le moteur sur toutes les étapes du plan. Cette commande peut remplacer les chemins empruntés entre le départ et l’arrivée. En déplaçant une étape du plan général, la trace importée reste visible et l’export attend le recalcul ou l’annulation de la modification.

## Retrouver ou retirer une modification

**Historique** ou **Ctrl+H** ouvre le panneau. Le menu du haut permet de retrouver chaque parcours ouvert dans cette fenêtre. L’historique reste en mémoire pendant la session, y compris si l’on quitte l’édition, exporte le GPX ou ouvre un autre parcours. À la fermeture du logiciel, les historiques et les brouillons sont perdus. Utiliser **Ctrl+S** pour conserver le tracé validé.

- Les numéros **M1**, **M2**… indiquent l’ordre des modifications. Le badge vert désigne l’état courant. Une ligne en retrait dépend de celle qui la précède dans la branche. Une retouche liée à plusieurs autres figure une seule fois dans l’arbre. Son infobulle précise tous ses parents.
- Un clic sélectionne une ligne. Pour une portion encore visible, la carte et le profil d’altitude la surlignent hors édition. **Voir sur la carte** la cadre. Les retouches qui seraient supprimées avec elle sont signalées en orange dans la liste.
- **Revenir ici**, un double-clic ou **Entrée** rétablit l’état choisi. Les opérations suivantes restent grisées et rétablissables. Valider une nouvelle modification à partir de cet état remplace cette suite.
- **Supprimer** ou **Suppr** retire la modification choisie et toutes celles qui en dépendent. Si plusieurs lignes sont concernées, une confirmation en donne la liste. **Ctrl+Z** annule la suppression entière en une fois. **Ctrl+Y** ou **Ctrl+Maj+Z** la rétablit.

Par exemple, **M1** contourne un gué et **M2** déplace le tracé près de l’arrivée. **M3** corrige le détour de **M1**. Supprimer **M1** retire aussi **M3** et conserve **M2**. OffRoad réutilise la géométrie validée de **M2**, même si le profil ou les préférences ont changé depuis.

Les dépendances suivent les portions de la trace et les repères modifiés. Deux passages qui se croisent sur la carte peuvent rester indépendants. Une modification qui réutilise une portion créée par une autre lui est rattachée. Un recalcul complet, une inversion ou une transformation du plan en boucle concerne tout le parcours.

Pendant l’édition, **Ctrl+Z** annule d’abord le geste, l’aperçu ou la dernière modification des bornes et passages. **Quitter l’édition** suspend le brouillon. **Ctrl+E** ou **Reprendre le brouillon** permet de le retrouver. **Annuler l’édition** abandonne le brouillon en conservant les retouches validées. Un glissement appliqué au relâchement du bouton forme une seule entrée dans l’historique.

## Préparer une sortie

1. Rechercher une commune, un point d’intérêt, une adresse ou des coordonnées avec **Ctrl+K**. Essayer `Foix`, `Col de Port`, `Lac du Salagou`, `10 rue de Metz, Toulouse` ou `42.963, 1.606`. Valider par Entrée. Cliquer sur le repère **+** pour ajouter le lieu à l’itinéraire.
2. Sur la carte, cliquer pour poser le départ **A**, puis l’arrivée **B**. Les clics suivants ajoutent les étapes avant B. Le clic droit permet de choisir explicitement le rôle d’un point, de copier ses coordonnées ou d’ajouter un favori. Glisser un repère pour le déplacer. Cliquer sur sa ligne à gauche pour le remplacer par une recherche ou par un clic sur la carte.
3. Activer **Boucle** pour revenir au départ. L’arrivée déjà placée devient la dernière étape. Désactiver la boucle rétablit l’arrivée. Le trajet retour peut reprendre les mêmes voies.
4. Choisir le profil, ouvrir **Options** pour les évitements et cliquer sur **Calculer l’itinéraire**. F6 et F7 sélectionnent le profil et lancent le calcul si deux points au moins sont présents. Toute modification du plan désactive l’export du résultat précédent.
5. Contrôler le tracé bleu. Une liaison en pointillés entre un repère et la voie indique un écart de position. Les écarts supérieurs à 30 m sont signalés. Ces liaisons ne font pas partie du trajet exporté. Rapprocher le repère du chemin souhaité si nécessaire.
6. Survoler le graphique pour situer le point sur la carte et lire l’altitude et le revêtement. Un clic sur le profil sélectionne une consigne proche. Cliquer sur une consigne recentre la carte. La touche **F** recadre l’ensemble.
7. Utiliser **Exporter GPX** pour le téléphone. Ouvrir **Roadbook** pour annoter la colonne **Notes**, exporter en PDF A4 ou imprimer. Les annotations restent dans la session du trajet et sur le document imprimé. Exporter le PDF avant un nouveau calcul ou la fermeture pour les conserver.

Le bouton à gauche de **Légende** désactive ou réactive l’affichage des niveaux. Ouvrir la légende le réactive. Des indications d’accès et de revêtement s’ajoutent aux niveaux de zoom élevés si les données sont présentes.

| Commande | Fonction |
|---|---|
| F1 à F5 | Voiture, vélo, marche, moto et poids lourd |
| F6 / F7 | VTT / enduro moto |
| Ctrl+E / Échap | Modifier une portion / quitter l’édition |
| Ctrl+H | Afficher ou masquer l’historique de la session |
| Ctrl+Z | Annuler, y compris après avoir quitté l’édition |
| Ctrl+Maj+Z ou Ctrl+Y | Rétablir |
| Ctrl+Entrée | Calculer ou arrêter le calcul |
| Ctrl+L | Basculer la boucle |
| Ctrl+Maj+L | Afficher ou masquer la légende des chemins |
| Ctrl+K ou Ctrl+F | Recherche hors ligne |
| Ctrl+G | Cartes locales et récupération des cartes d’Occitanie |
| Ctrl+O / Ctrl+S | Ouvrir / exporter un GPX |
| Ctrl+B ou Ctrl+P | Roadbook, PDF et impression |
| Ctrl+Q | Fermer |

On peut déposer un GPX sur la fenêtre. Un GPX importé puis réexporté sans recalcul conserve ses octets et ses extensions. Les tronçons séparés restent séparés et les points libres ne sont pas projetés sur la trace. Un fichier contenant seulement des points de route donne des distances à vol d’oiseau. Le lecteur accepte les GPX jusqu’à 32 Mio.

## Cartes et transfert sur un second poste

Les cartes sont extérieures à l’application. Copier les fichiers `*.obf` du dossier `~/.OffRoad/maps/` de la machine d’origine dans le même dossier sur le second poste. Conserver un seul exemplaire de chaque département. Si les deux fonds mondiaux sont présents, le fond complet est utilisé en priorité. Les noms avec et sans suffixe `_2` sont reconnus.

Dans **Cartes** avec **Ctrl+G**, utiliser **Dossier** pour sélectionner un autre jeu d’OBF, **Actualiser** après une copie et **Afficher** pour cadrer une carte. Les fichiers ZIP standard d’Occitanie et le fond mondial allégé peuvent être ajoutés avec **ZIP**. Cocher les cartes manquantes et cliquer sur **Télécharger** pour demander les fichiers à OsmAnd. Seule cette opération fait appel à Internet. Le lecteur accepte les archives ZIP ordinaires, stockées ou compressées par Deflate, jusqu’à 1 Gio. Il contrôle la taille, le CRC et les index OBF avant de rendre le fichier visible. Il conserve les cartes existantes.

La construction a été vérifiée sur Kubuntu 26.04 x86_64 avec les bibliothèques dynamiques de Qt 6.10.2, dont Qt OpenGL Widgets, ainsi qu’OpenGL et EGL. Si le binaire ne s’ouvre pas sur un autre système, reconstruire avec les sources incluses. Qt choisit son intégration de bureau habituelle, y compris Wayland si le greffon est installé.

## Exemples en ligne de commande

Les coordonnées se donnent dans l’ordre latitude, longitude. Les commandes de production d’un GPX ou d’un PDF n’ouvrent pas la fenêtre et refusent les fichiers de destination existants. Les commandes `--info`, `--gpx` et `--pdf` seules fonctionnent sans contexte graphique. L’option `--capture` utilise le même rendu de texture OpenGL, sur une surface EGL hors écran.

```sh
./offroad-qt --help
./offroad-qt -p vtt --sans-gues 42.963,1.606 42.918,1.582
./offroad-qt -p enduro --gpx sortie.gpx --pdf sortie.pdf 43.6541,3.333 43.6628,3.379
./offroad-qt --pdf roadbook.pdf demonstration/vtt-ariege.gpx
./offroad-qt --info --boucle -p vtt 43.6109,1.4532 43.5939,1.4447 43.5820,1.4352
./offroad-qt --capture carte.png --taille 1440x920 --position 43.6015,1.444,14
```

`--carte fichier.obf` est répétable et limite les cartes ouvertes. `--dossier chemin` indique un répertoire pour cette exécution. `--info` produit du JSON en mètres et secondes. Avec des latitudes négatives, séparer les options des coordonnées par `--`.

L’option `--portion` indique les deux distances cumulées en kilomètres depuis le départ. On peut ajouter plusieurs `--passage latitude,longitude`. Sans fichier de sortie, la commande ouvre l’aperçu à valider dans la fenêtre. Avec `--gpx` ou `--pdf`, elle produit directement le parcours complet modifié.

```sh
./offroad-qt -p vtt --sans-gues --portion 1.76:4.12 demonstration/vtt-ariege.gpx
./offroad-qt -p enduro --portion 1.14:9.72 --passage 43.67,3.319 --gpx variante.gpx demonstration/enduro-herault.gpx
```

## Fonctionnement et limites

- Le lecteur C++ décode les index OBF v2 des cartes standard. Il utilise les index vectoriels, d’adresses, de lieux et de routage. Le rendu et les libellés sont propres à cette application. Le catalogue intégré porte sur les treize départements d’Occitanie et le fond allégé. D’autres cartes locales du même format peuvent être ouvertes.
- Le calcul natif utilise A* sur les arcs orientés du réseau, avec points de passage projetés, voies à sens unique, obstacles et restrictions de virage. Les paramètres pertinents de `resources/routing/routing.xml` sont intégrés au binaire. Les modes VTT et enduro emploient respectivement les règles du vélo et de la moto. L’option d’évitement des gués traite les voies et les nœuds. Le profil poids lourd ne propose pas de saisir les dimensions ou la charge.
- La recherche est limitée à 1 km pour le raccord d’un point. Une recherche de trajet dépassant six millions de sommets chargés s’arrête avec un message. Pour les grandes traversées privilégier des parcours plus courts. Un point intermédiaire réutilise la même position pour les deux tronçons voisins.
- Les tracés, estimations, consignes, nombres de segments ou dénivelés peuvent différer d’OsmAnd. Les restrictions calendaires ou conditionnelles, le trafic, les mises à jour en direct, les voies de présélection et le guidage vocal ne sont pas gérés comme dans l’application mobile. La durée tient compte des vitesses du profil, des obstacles et de la montée pour le vélo et la marche. Le dénivelé brut reste approximatif et peut être partiel.
- Les exports calculés utilisent GPX 1.1 avec les extensions OsmAndRouterV2, les points de passage, les types de voie et les manœuvres. Les profils mobiles exportés sont `bicycle` et `motorcycle` pour les modes tout-terrain. Une relecture native contrôle la structure. L’ouverture sur un téléphone reste à vérifier.
- Pour toute sortie moto, contrôler l’ouverture des voies, les arrêtés locaux et la signalisation sur place. L’absence de restriction dans les données ne vaut pas autorisation. Les traces d’essai n’ont pas été reconnues sur le terrain.

## Construction indépendante

Les sources nécessitent un compilateur C++20, CMake 3.21 ou plus récent, Qt 6.4 ou supérieur (Core, Gui, Widgets, OpenGL, OpenGLWidgets, Network, Xml, Concurrent et PrintSupport), les en-têtes OpenGL, EGL et zlib et le fichier de profils fourni. Les tests emploient Qt Test. Le test d’archive utilise la commande `zip` si elle est présente. La vérification du lanceur peut utiliser `desktop-file-validate`. Sous Kubuntu, les paquets utiles comprennent `build-essential`, `cmake`, `qt6-base-dev`, `libgl-dev`, `libopengl-dev`, `libegl-dev`, `libqt6openglwidgets6`, `libqt6xml6`, `zlib1g-dev`, `libqt6svg6` pour les pictogrammes, `qt6-wayland` et `qt6-translations-l10n`.

Depuis la racine de l’ensemble des sources ou du paquet extrait, exécuter les commandes suivantes.

```sh
cmake -S qt -B qt/build -DCMAKE_BUILD_TYPE=Release
cmake --build qt/build --parallel 6
ctest --test-dir qt/build --output-on-failure
./qt/build/offroad-qt
```

Les tests d’interface utilisent le greffon Qt hors écran et un contexte OpenGL sur EGL. Le test `texture-opengl` vérifie les pixels lus dans ce contexte, le filtrage, le fondu et la réutilisation des textures. Les tests de terrain nécessitent les OBF dans `~/.OffRoad/maps/` et indiquent les cas ignorés s’ils manquent. Pour connaître les résultats détaillés, utiliser `QT_QPA_PLATFORM=offscreen ./qt/build/offroad-tests`. Dans le dossier de développement, `make qt`, `make test-qt` et `make paquet-qt` construisent respectivement le binaire, les tests et l’archive portable.

## Provenance

Le portage natif est distribué sous [GPL v3 ou ultérieure](COPYING). Le format OBF, le routage et les extensions GPX ont été étudiés à partir des sources d’[OsmAnd](https://github.com/osmandapp/OsmAnd/tree/02a7329f9e5ca6a490f45dca4f35a11c72f0b84f/OsmAnd-java), notamment `BinaryMapIndexReader`, les adaptateurs de lecture, `GeneralRouter`, `RouteResultPreparation`, `RouteDataResources` et `RouteSegmentResult`. Les [profils de routage](../resources/routing/routing.xml) viennent du dépôt OsmAnd-resources à la révision `1e2d2069fca91186238640fccea403053d1c4d40`. Voir sa [licence](../resources/LICENSE). Les données des démonstrations viennent des [contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright).
