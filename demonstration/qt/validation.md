# OffRoad Qt · validation sous Linux

Essais du 12 au 15 décembre 2026 sous Kubuntu 26.04 x86_64, Qt 6.10.2, GCC 15.2 et CMake 4.2.3. La commande `make paquet-qt` regroupe le binaire et les sources dans une archive Linux. Voir [le guide du portage](../../qt/README.md).

[Voir la fenêtre VTT](apercu-vtt.png) · [Voir la fenêtre enduro](apercu-enduro.png)

## OSM Topographique et carte seule · version locale 0.5.1

### Comparer deux fonds

Dans **Fond**, choisir **OSM Topographique · Tracestrack**. Après saisie d’une clé personnelle, comparer avec **F12**. En carte seule, **Maj+A** atténue les traits de la trace et des pistes pour mieux voir le fond.

La suite `offroad-testtopo` utilise une clé fictive et des images de test fournies par un serveur local. Elle vérifie les coordonnées des tuiles, les changements de fond, le cache en mémoire, l’annulation des requêtes, les refus d’accès, les quotas, les redirections et le retour aux cartes locales. Pour l’Ariège, la couche de pistes et d’accès privés a été comparée au rendu sur fond transparent avec le même cadrage et le même facteur d’échelle.

Les essais graphiques avec des tuiles de test ont couvert les menus **Fond** et **Cartes**, la saisie masquée, les bascules **Pistes** et **F12** et la carte seule en 1 600 × 1 200 et en 4K. Sur le même cadrage, le retour au fond topographique n’a demandé aucune nouvelle tuile. La vérification du service en production nécessite une clé personnelle.

### Voir le chemin sous une trace

Avec [la boucle de Foix](boucle-foix.gpx), centrer la carte près du point 574 et passer en carte seule avec **Maj+F11**. Le chemin entre le croisement et P1 change de représentation par rapport au sentier qui part vers l’est. **Maj+A** permet de le lire directement sans perdre le tracé.

| Affichage normal | Après Maj+A |
|---|---|
| ![Tracé fléché de Foix à 80 %](trace-normale.png) | ![Piste et sentier sous la trace à 50 %](trace-translucide.png) |

Les captures proviennent du rendu OpenGL sur écran virtuel X11 en 1 600 × 1 200, avec les données des [contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright). Les tests contrôlent l’opacité d’une trace qui se croise et celle des pistes sur les quatre échelles de la légende. Le canal alpha passe de 204 à environ 128 sur 255, puis revient à 204. Le GPX et la position d’historique sont conservés.

Sous KWin Wayland virtuel en 3 840 × 2 160 à 145 %, deux pressions sur **Maj+A** ont rendu une image identique au pixel près, avec ou sans GPX. Le changement d’opacité a également été vérifié sur CartoExploreur, deux cartes Garmin et un serveur local de tuiles de test. La bascule n’a demandé aucune nouvelle tuile. Les essais de **Maj+F11** depuis une fenêtre normale, maximisée et déjà en plein écran ont vérifié l’absence de boutons, les mouvements de la carte et la restitution du profil, du défilement et des bornes A et B. Le pilote utilisé pour ces tests est Mesa llvmpipe.

### Trouver et installer la carte d’un lieu

- Des téléchargements réels dans des dossiers temporaires ont fourni les cartes régionales d’Andorre et de Monaco. À Andorre-la-Vieille, un trajet à pied entre `42.4979185,1.5032264` et `42.5071,1.5218` a été calculé hors ligne avec le seul OBF téléchargé. Il comporte 167 points pour 2,07 km.
- Le catalogue testé contient 1 046 régions reconnues. Le test facultatif `realCatalogue` contrôle les régions retenues pour dix-sept positions, dont Foix, Barcelone, Paris, Tokyo, Montréal, Rio de Janeiro, Nairobi et Sydney. Pour le reproduire, faire pointer `OFFROAD_TEST_WORLD` vers un dossier réunissant `catalogue/regions.ocbf`, `catalogue/cartes.xml.gz` et `maps/Andorra_europe.obf`.
- À Foix, les menus **Fond** et **Cartes** ont proposé le fond OSM, CartoExploreur, deux fichiers Garmin et les deux échelles IGN en ligne. À Andorre-la-Vieille, le fond OSM et une carte Garmin couvrant le lieu ont été proposés. Le nombre varie avec les fichiers enregistrés sur le poste.
- La suite `offroad-testworld` utilise des serveurs HTTP locaux pour reproduire les réponses, les retards et les pannes sans interroger les services publics. Elle contrôle notamment la saisie sans requête réseau, le choix par coordonnées, les îles et les enclaves, le cache, les tuiles visibles, l’annulation, la reprise, le changement de document et la conservation des fichiers existants. Un téléchargement qui se termine pendant que **Cartes** est ouvert ajoute la carte sans décocher les autres choix.

## Boucles et trèfles · version locale 0.4.1

### Recalcul de traces fermées

Sur un parcours VTT de 55,51 km dans la Montagne Noire, les relevés de départ et d’arrivée sont distants de 6,13 m. Le profil Moto testé exclut onze catégories. Avec **Respect de la forme** à **1**, le calcul antérieur donnait 105,30 km, dont 73,28 km sur des portions empruntées dans les deux sens, en cumulant les deux passages. Il comportait huit demi-tours directs. Avec la même trace et les mêmes choix de voies, la version 0.4.1 présente cinq solutions. Chacune revient à son départ et utilise chaque arête au plus une fois.

| Réglage | Distance | Écart moyen de forme | Distance sur des arêtes reprises |
|---|---:|---:|---:|
| Longueur · 0,5 | 55,64 km | 859 m | 0 m |
| Équilibre · 1 | 57,59 km | 623 m | 0 m |
| Forme · 2 | 52,17 km | 599 m | 0 m |

Le départ du circuit équilibré est à 15 m du début du GPX et à 9 m de sa fin. Les 31,14 km d’accès moto incertain restent signalés. Les fichiers personnels sont conservés hors des sources et du paquet.

### Contrôle de la géométrie

Un banc local utilise 53 GPX distincts d’un seul tronçon, de 2,45 à 68,25 km, dont les extrémités remplissent le critère de boucle. Les essais de création reprennent le départ et le relevé à mi-distance, puis le départ et les relevés au tiers et aux deux tiers du trajet. Ils emploient le même calcul que **Ctrl+L**. Chaque résultat est relu après export GPX. Le contrôle compare les arêtes entre coordonnées successives indépendamment du sens et ignore les doublons sans distance aux étapes.

| Profil | Recalculs aboutis sur 53 | Propositions GPX vérifiées | Créations à deux points sur 53 | Créations à trois points sur 53 |
|---|---:|---:|---:|---:|
| Moto | 51 | 122 | 46 | 41 |
| VTT | 53 | 155 | 51 | 47 |
| Rando pédestre | 53 | 140 | 53 | 52 |

Les 417 propositions et les 290 circuits créés n’ont donné aucune répétition d’arête. Les cas restants n’ont pas produit de circuit. Sur les deux parcours de randonnée refusés en moto, le réseau autour du départ ne permettait pas de retenir une composante assez étendue dans la zone explorée. Des routes distinctes peuvent rester proches. La carte et la signalisation restent à contrôler sur le terrain.

### Essais reproductibles

- Avec la carte de l’Ariège, ouvrir [la boucle de Foix](boucle-foix.gpx) puis choisir **Moto**, décocher G4, G5, Sentier et Chemin équestre et laisser les autres catégories cochées. **Ctrl+Alt+R** puis le réglage **1** donnent [l’aperçu en tirets bleus et vert fléché](boucle-foix-moto.png). Le détour est important et le volet le signale.
- Pour vérifier un trèfle, ouvrir [le GPX de Nîmes](trefle-nimes.gpx) avec la carte du Gard. Les [trois pétales](trefle-nimes.png) passent par le même carrefour. Un autre exemple par coordonnées figure dans le [guide](../../qt/README.md#boucles-et-parcours-en-trèfle).
- Le test `offroad-testcircuits` couvre les voies à sens unique, les branches en impasse, les véritables ponts du graphe, les carrefours, les chaussées proches, les exclusions, l’annulation et les commandes de création. Le test `conversionWithParts` de la suite `offroad-testworkshop` contrôle les coupures. Le paramètre facultatif `OFFROAD_TEST_BOUCLE` permet d’essayer un autre GPX en boucle avec le profil Moto du poste. L’OBF correspondant doit être installé.
- Sur écran virtuel X11 en 1 600 × 1 200 et sous KWin Wayland en 3 840 × 2 160 à 145 %, les essais ont couvert le recalcul avec comparaison par **Espace**, l’application, **Ctrl+Z** et une création en huit avec **Ctrl+L** puis **Ctrl+Entrée**. Un refus de recalcul sur une trace de randonnée a laissé le GPX et la position d’historique inchangés.

## Fonds cartographiques · version locale 0.4.0

### Essais sur les données locales

Les cartes utilisées pour ces contrôles ne sont pas redistribuées. Les GPX de démonstration restent les mêmes que dans la version 0.3.0.

- **CartoExploreur.** Les 26 images CD des 13 départements d’Occitanie ont passé le contrôle bzip2. Pour l’Ariège Est, 24 lectures à des positions différentes, y compris en fin de fichier, ont été comparées à la décompression complète de l’ISO. Le lecteur accède ensuite aux blocs utiles à partir d’un index de positions.
- **Inventaire.** Le dossier d’essai comprend 182 images CD. Le lecteur utilise les 179 archives métropolitaines, Corse comprise, soit 5 940 feuilles distinctes de 10 km après retrait des doublons. Les CD métropolitains sont identifiés **IGN_TOP25**. Les trois CD de Guyane et de La Réunion utilisent une variante non gérée. La série 1:100 000 est consultée dans l’explorateur officiel.
- **Contrôle des défauts.** Dans l’archive de Haute-Marne Sud, un des 694 blocs bzip2 est illisible. Le défaut a été confirmé par l’utilitaire système. Le lecteur exclut ce bloc et affiche la feuille concernée au niveau intact disponible. Deux feuilles d’Ardèche ont aussi demandé une autre résolution à certains endroits. Les originaux restent inchangés.
- **Projection.** Pour Foix, Toulouse et Paris, la conversion du WGS 84 vers le Lambert II étendu est comparée aux résultats de PROJ. Le même contrôle en Lambert IV porte sur Ajaccio et Bastia. L’écart inférieur à cinq centimètres avec ce calcul de référence ne donne pas la précision des relevés GPS, des routes ou de la carte papier.
- **Garmin.** Le lecteur a ouvert une carte TOPO France v4 PRO à blocs GMP et une carte sudtopo à fichiers TRE, RGN et LBL. Les deux utilisent les styles TYP contenus dans les fichiers IMG.

Les départs et arrivées du [tableau des cas d’Occitanie](../../qt/occitanie.tsv) ont servi à contrôler deux vues par département et par fond au zoom 15, avec un facteur 1,45. Les **78 vues** sur CartoExploreur et les deux Garmin ont toutes fourni une image. Pour les 39 vues de départ, les géométries, niveaux et indicateurs d’accès privé des pistes OSM ont été comparés au rendu OBF seul.

### Édition et comparaison IGN

Un test supplémentaire charge la trace VTT de l’Ariège, sélectionne les bornes 116 et 216 et tire le tracé vers un passage fixé. L’export en mémoire est identique sur les quatre fonds, OSM compris. L’annulation retrouve les octets du GPX initial. Le changement de fond ne modifie ni l’historique ni les numéros de sélection.

Les essais graphiques ont couvert le bureau virtuel KWin Wayland en 3 840 × 2 160 à 145 % et un écran virtuel X11 en 1 600 × 1 200. Ils comprennent le rappel du fond précédent avec **F12**, la lecture de la légende, la superposition des pistes et l’aperçu d’un raccourci. Dans une vue de comparaison, le SCAN 25 et le SCAN 100 ont été affichés autour de Foix dans l’[explorateur officiel](https://cartes.gouv.fr/aide/fr/guides-utilisateur/visualiseur-cartographique/partager-une-carte/), avec la trace dessinée dans Qt. Le site et l’accès au réseau conditionnent cet affichage.

Pour reproduire les tests automatisés avec ses propres cartes couvrant Foix, définir `OFFROAD_TEST_FONDS` avec une liste de chemins séparés par des deux-points. Sans cette variable les tests utilisent des dalles de couleur synthétiques. Les tests de la vue Web ne font pas de demande réseau automatique.

```sh
make test-qt
QT_QPA_PLATFORM=offscreen OFFROAD_TEST_FONDS="/chemin/vers/mes-CD:/chemin/vers/carte.img" \
    qt/build/offroad-testbackgrounds
```

## Édition unifiée et changement d’activité · version locale 0.3.0

### Les gestes dans la fenêtre

Sur un bureau KWin Wayland virtuel de 3 840 × 2 160 à 145 %, la saisie des points 410 et 697 de la boucle de Foix, suivie de **C**, a encadré 288 relevés et 7,10 km. Le clic sur le [losange P1](passage-foix.png) suivi de **Suppr** a réduit cette partie à **2,09 km**, soit 102 relevés de 410 à 511. Le contrôle automatisé compare aussi chaque coordonnée extérieure à la portion d’origine. Après avoir replié **Détails**, **Ctrl+Z** a rétabli les bornes initiales. Le glissement de la poignée A jusqu’au nº 417 a réduit la sélection à 6,91 km sans modifier le GPX. [Comparer la liaison sans P1](retrait-foix.png).

Les contrôles Qt couvrent également les deux occurrences du même carrefour aux nº 465 et 622, un relevé de 50 000 points, la pose et la libération d’une contrainte, l’insertion d’un détour puis le déplacement et le retrait de son passage sur GPX brut et indexé, un repère libre conservé après recalcul et la réouverture d’une sélection dans un projet. Ils vérifient la géométrie des points voisins et la restauration par l’historique.

Un test de cadrage supplémentaire ouvre une trace puis plusieurs GPX et centre la carte explicitement avant le prochain rafraîchissement. Les niveaux 16 et 17 ainsi demandés doivent être conservés. Une demande de cadrage automatique en attente retarde l’annonce de disponibilité de la carte. Un déplacement explicite annule cette demande.

### Une liste de chemins par profil

Le [module Chemins autorisés](chemins-profil.png) propose 33 cases dans quatre groupes. Les essais utilisent des préférences temporaires. Une ancienne catégorie réservée au glissement devient exclue. Les changements sur un profil restent indépendants des autres profils. Les tests comparent les balises des segments calculés, notamment lors du glissement direct, du recalcul entre deux bornes, d’un raccourci et de l’adaptation complète.

### Adapter la boucle de Foix

Exemple reproductible sur la carte de l’Ariège de décembre 2026. Ouvrir `demonstration/qt/boucle-foix.gpx` (24,46 km), choisir **Moto**, puis partir de toutes les cases cochées. Décocher G4, G5, Sentier, Chemin équestre, S3 à S6, les états du sol 5 à 8 et les classes de randonnée T2 à T6. Les niveaux inconnus restent cochés dans cet exemple. Cliquer sur **Recalculer toute la trace**.

| Priorité | Distance | Écart moyen de forme | Longueur avec accès moto à vérifier |
|---|---:|---:|---:|
| [0,5 · Longueur](adaptation-longueur.png) | 32,00 km | 541 m | 4,03 km |
| [1 · Équilibre](adaptation-equilibre.png) | 34,74 km | 387 m | 8,53 km |
| [2 · Forme](adaptation-forme.png) | 45,96 km | 253 m | 20,36 km |

Sept solutions sont disponibles dans cet exemple. Le test vérifie que l’écart moyen de forme ne croît pas quand on augmente la priorité à la forme, et que l’écart absolu de longueur ne diminue pas. Les coupures, les repères libres et le profil d’activité sont relus dans les GPX de sortie. Le lecteur indépendant d’OsmAnd a relu 1 123 segments de guidage dans dix exports d’essai, dont les variantes Moto et Rando pédestre. Ces essais ne vérifient ni les conditions sur le terrain ni l’affichage sur un téléphone.

Les sections suivantes conservent les mesures des versions antérieures et leurs anciennes captures. Les libellés et la présentation ont évolué depuis ces essais.

## Projets, variantes et sélections multiples · version locale 0.2.0

[Ouvrir les trois variantes de Foix](variantes-foix.orqt) · [Comparer les parcours](atelier-variantes.png) · [Aperçu du raccourci](atelier-raccourci.png) · [Sélection disjointe](atelier-plages.png) · [Guide des exercices](../../qt/atelier.md)

Les numéros de points ci-dessous sont ceux de la [boucle initiale](boucle-foix.gpx). Les montées sont les estimations de la carte locale d’Ariège, sans dalles de terrain supplémentaires.

| Variante | Bornes dans l’éditeur | Points | Distance | Montée estimée | Gués cartographiés |
|---|---|---:|---:|---:|---:|
| Référence | Parcours entier | 1 141 | 24,46 km | 1 191 m | 3 |
| Raccourci VTT | 410 à 697 | 955 | 19,45 km | 898 m | 2 |
| Retrait de l’aller-retour | 465 à 622 | 984 | 21,07 km | 1 032 m | 3 |

Le trajet de 7,10 km entre les points 410 et 697 est remplacé par une liaison de 2,09 km. Le second exercice conserve un seul exemplaire du carrefour où se rejoignent les deux bornes. Le raccourcissement refuse un raccord hors réseau, la suppression d’une boucle complète ou un gain inférieur à un mètre. Ces essais ne préjugent pas de la praticabilité sur le terrain.

Les trois suites Qt ont donné **93 contrôles généraux, 42 contrôles de l’éditeur et 32 contrôles des nouvelles fonctions**, soit 167 réussites, sans échec ni cas ignoré avec les cartes locales. Le test séparé des textures OpenGL a réussi.

Le projet a été rouvert sans les GPX sources ni carte routable. L’annulation et le rétablissement du raccourci ont conservé les deux autres parcours. Les tests de sauvegarde vérifient également la réouverture d’une proposition non appliquée, de dessins en cours, des notes, des exclusions et d’un historique après suppression sélective. Une ouverture impossible doit laisser le projet courant disponible.

Sur un bureau KWin Wayland virtuel de 3 840 × 2 160 à 145 %, les gestes sur le fond de carte ont produit **2 plages et 222 points**, puis **4 plages et 257 points** après ajout, puis **8 plages et 201 points** après soustraction. Copier et ajouter ces 201 points à une variante de la boucle a donné **1 342 points et 9 tronçons**. L’annulation a restauré la sélection et les 1 141 points d’origine. Dans le même environnement, la saisie des deux numéros, **S**, **Ctrl+Maj+D**, **Ctrl+Z** et **Ctrl+Y** ont fait passer la sortie de 1 141 à 955 points, puis à 1 141 et à nouveau à 955. **Maj+F8** a ouvert le guide et **F7** puis **F6** ont changé le profil dans la légende d’accès. La suite Qt de l’atelier a également été relancée aux facteurs 1,45 et 2.

Une série complémentaire de 60 sélections sur les sorties d’Ariège et d’Hérault, de Foix, de Toulouse et sur une version sans guidage de la boucle a produit 420 exports. La relecture a vérifié l’ordre des points, les coupures et les mesures conservées, y compris aux jonctions de même position. Sur un sous-ensemble complété des exemples de routage et de relief, les lecteurs `GpxUtilities` et `RouteImporter` d’OsmAnd ont retrouvé les indices et les **12 337 segments de guidage de 172 fichiers**. Cet essai est distinct d’une ouverture dans un téléphone.

### Couper le début ou la fin après une sélection rectangulaire

Sur la [trace VTT d’Ariège](../vtt-ariege.gpx), le rectangle contient les points 165 à 211. Dans l’[aperçu de Couper avant](atelier-coupe-avant.png), les 164 points à retirer sont indiqués en orange et les 379 points conservés restent visibles sur le tracé vert. Le nouveau départ est le point 165. Après validation, les 47 points du rectangle restent sélectionnés et portent les numéros 1 à 47. **Couper après** permet alors de garder ces 47 points, soit 1,44 km. Deux annulations restaurent la trace de 543 points et la sélection initiale.

Ce scénario a été vérifié en plein écran sous KWin Wayland virtuel à 145 % sur 3 840 × 2 160. Les essais Qt contrôlent le dessin des cercles, la comparaison avec **Espace**, les deux ordres de coupe et la reprise d’une coupe en attente à la jonction de deux tronçons. Un rectangle vide laisse les points visibles.

### Lecture du terrain près de Foix

Les trois positions du [GPX sans altitude](relief-foix.gpx) tiennent dans une seule dalle kilométrique en Lambert-93. Les grilles à 1 m et à 5 m ont été téléchargées par [WMS Raster](https://cartes.gouv.fr/aide/fr/guides-utilisateur/utiliser-les-services-de-la-geoplateforme/diffusion/wms-raster/) depuis le [MNT IGN RGE ALTI](https://www.data.gouv.fr/datasets/rge-alti-r). Une seconde demande a réutilisé la dalle. Le profil et le report ont été contrôlés sans OBF. L’application a conservé les trois couples latitude-longitude. L’annulation a rétabli le GPX initial.

| Latitude, longitude | Grille locale 1 m | Grille locale 5 m | [Service de calcul de l’IGN](https://cartes.gouv.fr/aide/fr/guides-utilisateur/utiliser-les-services-de-la-geoplateforme/calcul-altimetrique/) |
|---|---:|---:|---:|
| 42,963 · 1,606 | 386,83 m | 386,91 m | 386,86 m |
| 42,963 · 1,611 | 388,04 m | 388,11 m | 387,76 m |
| 42,968 · 1,612 | 486,92 m | 486,52 m | 487,69 m |

Sur ces trois points, l’écart maximal entre la grille locale à 1 m et le service IGN est d’environ 0,77 m. Cette comparaison porte sur deux lectures du relief. Elle ne mesure pas l’erreur par rapport à une altitude relevée sur le terrain. Le service de calcul en ligne a servi uniquement à ce contrôle indépendant. Après téléchargement, l’application interpole les hauteurs localement.

## Édition au clavier et à la souris

[Guide des gestes](../../qt/edition.md) · [Sélection à 1 600 × 1 200](editeur.png) · [Grand écran](edition-grand-ecran.png) · [Commandes F8](raccourcis.png) · [Analyse du relief](edition-analyse.png)

Avec les cartes locales des 13 départements, `make test-qt` a donné **93 contrôles dans la suite générale et 42 dans celle de l’éditeur**, sans échec ni cas ignoré. Le contrôle distinct des textures OpenGL a réussi. Les 14 cas ciblés sur la disposition et les gestes passent aussi aux facteurs d’échelle 1,45 et 2.

Les tests d’interface contrôlent la présence simultanée de la liste de points, de la carte, du profil réglable, des propriétés de la sélection et de l’historique. La carte occupe 879 × 849 pixels logiques dans une fenêtre de 1 600 × 1 200 et 1 766 × 1 084 dans une fenêtre de 2 649 × 1 490. La disposition a aussi été vérifiée à 3 840 × 2 160. Les dimensions indiquées sont celles des captures avec le thème Breeze.

Un essai distinct a fait tourner l’application sous KWin Wayland dans un écran virtuel de 3 840 × 2 160 à 145 %, avec Mesa llvmpipe. Les événements souris et clavier injectés dans le compositeur ont permis de passer en plein écran, d’ouvrir l’éditeur, de sélectionner 101 points sur le profil, de les cadrer, de recalculer la plage, d’appliquer, d’annuler et de rétablir le changement, puis d’afficher les commandes. Le contrôle séparé des textures EGL a utilisé le pilote NVIDIA avec une GeForce RTX 3060. Le bureau personnel et ses raccourcis globaux ne sont pas intervenus dans cet essai.

Sur une version densifiée de la trace d’Ariège, les clics ont permis de sélectionner le point 18 073 depuis le profil. **Suppr** a ramené le nombre de points de 48 780 à 48 779. **Ctrl+Z** a restauré les 48 780 points et **Ctrl+Y** a rétabli la suppression. Un essai distinct dans la liste vérifie qu’un clic simple sur la borne active sélectionne cette seule ligne et qu’un clic droit à l’intérieur de la plage conserve les deux bornes.

Sur la [trace VTT d’Ariège](../vtt-ariege.gpx), les bornes 116 et 216 donnent une plage de 2,37 km. Le [recalcul avec évitement des gués](edition-routage.png) fait passer la sortie de 11,57 à 12,49 km et de 543 à 566 points. Dans [l’aperçu](edition-detour.png), le tracé conservé est bleu, la portion initiale en tirets orange et la proposition en vert. **C** cadre les deux variantes. Le test de comparaison confronte les images obtenues avec **Espace** et le bouton **Voir l’original**, puis vérifie la restitution de l’aperçu au relâchement.

Le rattachement à 30 m a trouvé une correspondance pour les 11,57 km de la trace VTT, les 24,46 km de la boucle de Foix et les 23,32 km du parcours enduro de l’Hérault. Ces distances mesurent la couverture du tracé d’origine. La géométrie proposée peut varier. La boucle de Foix recalée mesure par exemple 24,42 km.

Un contrôle supplémentaire a porté sur 972 opérations avec relecture de l’export dans le lecteur C++, dont 225 effectuées au voisinage des étapes de la boucle de Foix. Il vérifie la longueur, les repères et la continuité des indices à l’intérieur de chaque tronçon. Les lecteurs indépendants `GpxUtilities` et `RouteImporter` d’OsmAnd ont aussi relu 23 fichiers et 2 334 segments de guidage. Les essais incluent une alternance vélo, moto et vélo ainsi que le nom, le groupe, l’icône et la forme d’un repère libre. Ces lecteurs servent uniquement au contrôle externe. L’ouverture et le guidage dans l’application du téléphone restent à vérifier.

## Historique de la session

[M1 sélectionnée et M3 en retrait](historique.png) · [M2 seule après suppression](historique-apres.png)

Les captures montrent trois recalculs locaux de la [trace VTT d’Ariège](../vtt-ariege.gpx). M1 évite un gué, M2 impose un passage plus loin sur le parcours et M3 reprend une partie du détour de M1. Les distances indiquées dans le panneau sont celles du parcours au moment de chaque retouche.

| État | Distance | Résultat |
|---|---:|---|
| GPX initial | 11,57 km | 543 points |
| M1 | 12,49 km | 23 points de plus |
| M1 puis M2 | 14,54 km | M2 commence au km 7,15 |
| M1 puis M2 puis M3 | 15,43 km | M3 dépend de M1 |
| Suppression de M1 et M3 | 13,62 km | M2 commence désormais au km 6,23 |

Le GPX obtenu est identique octet pour octet au résultat de M2 appliquée seule à la trace d’origine. **Ctrl+Z** restaure les trois opérations, **Ctrl+Y** rétablit la suppression. Un autre essai reproduit ce contrôle avec trois glissements du bouton gauche, en entrant et en sortant de l’édition entre les gestes. Le troisième déplace le repère du premier. Là aussi, le résultat de la suppression est identique à celui du deuxième geste isolé.

Les contrôles couvrent également une modification liée à deux branches, des bornes entre deux points, un GPX brut à plusieurs tronçons, les étapes déplacées, les notes du roadbook, le recalcul complet et la reprise d’un brouillon après ouverture d’un autre GPX. Une série de 82 déplacements vérifie l’accès aux lignes profondes de l’arbre. En désactivant le cache des anciennes géométries, on retrouve les mêmes octets. L’interruption d’une reconstruction et le refus d’un raccord incohérent gardent l’état précédent.

Un essai complémentaire a repris les points de la trace d’Ariège puis ajouté le retour sur ces mêmes points en sens inverse. Deux détours concernent l’aller et deux le retour, aux mêmes endroits. Les quatre retouches ont été appliquées dans les 24 ordres possibles. Dans chacun des 96 cas de suppression individuelle, le GPX est identique à celui qui résulte des trois autres retouches appliquées dans le même ordre. L’annulation et le rétablissement de chaque suppression ont également été vérifiés.

Les onze tests d’historique passent avec Breeze aux échelles 125 % et 200 %. Les six scénarios de fenêtre passent également avec le composant OpenGL de l’application sur un écran EGLFS virtuel, en OpenGL 3.2 avec Mesa llvmpipe.

## Sens du parcours et classes de chemins

[Boucle près de Foix](sens-boucle.png) · [GPX de cette boucle](boucle-foix.gpx) · [Grades de piste en Ariège](legende-pistes.png) · [Cotation VTT dans le Gard](legende-vtt.png)

Les chevrons sont placés en pixels à l’écran. Le contrôle vérifie les quatre branches d’un croisement, une boucle en huit, deux passages en sens opposés sur une même voie, les coupures entre tronçons et le zoom sur une ligne dont les deux extrémités sont hors champ. La boucle de 24,46 km est un exemple de calcul sur carte. Elle n’a pas été reconnue sur place.

Sur cette boucle de 1 141 points, le placement des chevrons seul a pris 0,12 ms en médiane et 0,18 ms au 95ᵉ percentile. La mesure porte sur 201 vues de 1 081 × 667 pixels avec trois niveaux de zoom d’amplitude, hors projection des coordonnées, dessin et présentation OpenGL.

Les mesures suivantes ont été réalisées entre le départ et l’arrivée. Elles portent sur les catégories retirées de la liste de routage.

| Calcul sur les OBF locaux | Réglage initial | Classe décochée | Nouveau trajet |
|---|---:|---|---:|
| VTT en Ariège | 11,57 km | G5, soit environ 1 075 m sur la référence | 10,13 km sans G5 |
| Moto dans l’Hérault | 23,32 km | G3, soit environ 2 099 m sur la référence | 12,82 km sans G3 |

Les points sont projetés sur le réseau admissible. Ces distances ne mesurent donc pas à elles seules la qualité du parcours. Les contrôles vérifient les classes de chaque segment. Dans la version 0.3.0, les pistes sans grade décochées restent exclues pendant un glissement. Une voie décochée sous le pointeur provoque un avertissement.

## Raccords du glissement et accès privés

[Passage privé après glissement](acces-prive.png) · [Contournement après recalcul classique](contournement.png) · [Zone privée et légende](zone-privee.png)

Le test d’Ariège part d’un calcul VTT de 2,59 km sur des voies sans balise d’accès privé. En tirant la trace sur un sentier marqué `access=private`, la proposition passe à 0,88 km. La fiche signale l’accès privé, les hachures suivent le tracé et les attributs du segment sont relus dans le GPX. En recalculant la même portion entre ses deux bornes, sans tirer le tracé, on retrouve le trajet de 2,59 km. Ces essais de logiciel ne vérifient aucune autorisation de circulation.

En Moto dans l’Hérault, un raccord automatique trop éloigné peut être rapproché de la prise, dans la portion initiale uniquement. Les bornes manuelles restent fixes. En cas d’échec, le message précise quel raccord pose problème.

Une série complémentaire de 107 gestes simulés sur une trace GPS locale a donné 104 propositions valides contre 89 avant modification. Les 10 erreurs de raccord ont disparu sur cet échantillon. Les trois refus restants concernent des positions de souris situées à plus de 30 m du réseau au zoom testé. La trace d’essai personnelle est conservée hors du projet.

La suite d’interface a aussi été exécutée sur une surface virtuelle EGLFS avec OpenGL 3.2, Mesa llvmpipe et le thème Breeze. L’ouverture du menu dès le démarrage a été répétée dix fois. Les essais hors écran ont couvert le zoom d’interface à 125 % et 200 %. Le bureau Wayland physique reste à vérifier.

## Zoom OpenGL

[Voir les 6 secondes de zoom avant et arrière](zoom.mp4) sur la [trace VTT d’Ariège](../vtt-ariege.gpx). Les événements de molette visent le même point de la trace. La vidéo enregistre la fenêtre Qt sur un écran virtuel de 1 440 × 920 pixels. Le widget OpenGL et les contrôles Qt sont visibles ensemble.

Sur cet essai, le premier cran est passé du niveau 13,25 au niveau 14,25 en 208 ms avec 12 positions intermédiaires distinctes. Sur l’aller-retour de quatre niveaux, le décalage maximal mesuré sous le pointeur est resté inférieur à 0,04 pixel logique. Les tests couvrent les crans rapprochés, l’inversion pendant le mouvement, le changement de point visé, les touches et boutons de zoom, les limites et l’interruption par déplacement de la carte.

La fenêtre a été testée avec `QOpenGLWidget` sous EGLFS, sur une surface EGL virtuelle avec Mesa llvmpipe. Les essais ont réussi avec OpenGL 4.6 et avec le pilote limité à OpenGL 3.2 et GLSL 1.50. Avec OpenGL 3.1 ou sans contexte graphique, l’application affiche une erreur et sort avec le code 1. Le GPU physique et le bureau Wayland de l’utilisateur restent à vérifier.

Un essai séparé à Toulouse au niveau 14 a présenté 121 vues d’un même fond avec un seul transfert de texture. À l’échelle initiale, les pixels OpenGL correspondent exactement au fond original recadré à 100 %, 125 % et 200 %. Avec llvmpipe à 100 %, la médiane des 120 changements d’échelle du fond seul est de 0,44 ms sous OpenGL et de 0,45 ms avec QPainter. Ces mesures excluent le premier transfert, la trace et les autres éléments de la fenêtre. Elles ne prédisent pas les performances sur carte graphique.

### Préparation du fond sur le processeur

Le dessin des routes se répartit sur six bandes au maximum à partir du zoom 13. Ces mesures du 12 décembre précèdent le nouveau style des chemins. Le tableau donne les médianes de onze rendus par version après chauffe, en alternant les versions sur les mêmes OBF. L’image de 1 220 × 960 pixels inclut la marge de 80 pixels sur chaque côté, avec **Pistes** activé et une échelle de 100 %. Chaque image chronométrée a été comparée pixel par pixel à la référence.

| Vue | Zoom | Avant | Après |
|---|---:|---:|---:|
| Toulouse | 13 | 193,8 ms | 114,1 ms |
| Toulouse | 14 | 140,0 ms | 80,0 ms |
| Toulouse | 15 | 168,3 ms | 126,6 ms |
| Foix | 13 | 97,3 ms | 74,5 ms |
| Foix | 14 | 58,8 ms | 43,4 ms |
| Foix | 15 | 45,0 ms | 34,5 ms |

Une deuxième comparaison de la version finale a couvert 100 vues supplémentaires autour de sept points d’Occitanie, avec des zooms de 13 à 19, **Pistes** activé ou désactivé et des facteurs d’échelle de 1 à 2,25. Aucune différence de pixel n’a été relevée après chauffe.

## Recalcul en maintenant le bouton gauche

[Démonstration de 8 secondes](glissement.mp4) · [Bouton maintenu](glissement-vtt.png) · [Après le relâchement](glissement-apres.png) · [GPX modifié](glissement-vtt.gpx)

Le test tire la [trace VTT d’Ariège](../vtt-ariege.gpx) du premier gué vers un chemin voisin. Le parcours de 11,57 km et trois gués cartographiés devient un trajet de 12,40 km et deux gués. La capture montre le calcul Qt réel sur les OBF locaux. Qt Test simule le bouton maintenu et le déplacement du pointeur sur un écran virtuel. Le relâchement produit une seule opération. Ctrl+Z restitue les octets du GPX initial.

Le moteur limite le lancement des recherches à une toutes les 32 ms pendant le mouvement. Il conserve uniquement la dernière position en attente. Le relâchement transmet la position finale sans attendre la prochaine échéance. Le calcul se fait en arrière-plan et la fusion avec le GPX une seule fois après le relâchement. La fréquence visible dépend de la taille de la recherche et de la machine.

Un essai distinct sur les 13 départements a comparé cinq positions du passage mobile pour chacun des 26 cas VTT et enduro. Les 130 résultats du moteur avec réutilisation des voies ont concordé avec le calcul indépendant. Le temps médian de calcul seul, hors affichage et fusion, était de 8,93 ms à la première position puis de 2,49 ms aux quatre suivantes sur cette machine. Chaque essai utilisait uniquement la carte du département concerné.

Les contrôles couvrent aussi les mouvements rapides, la dernière position reçue au relâchement, un dernier point inaccessible, une absence totale de solution, la perte de la souris, Échap, le déplacement de la carte avec Maj, les étapes, les tronçons séparés, les traces sans extensions et les trajets calculés dans la fenêtre. La session Wayland réelle reste à vérifier.

Le test de redémarrage part d’un fichier de préférences temporaire contenant `directDrag=false`. À l’ouverture, tirer la trace modifie le parcours et laisse la carte fixe. Après une suspension dans **Options**, **Ctrl+E** permet encore de tirer la ligne. La réouverture de la fenêtre rétablit le glissement direct.

## Échelle du profil d’altitude

Le test utilise une copie en mémoire du [parcours d’Ariège](../vtt-ariege.gpx). Il place les deux altitudes extrêmes, −12 m et 1 600 m, dans la zone qui sera remplacée. Le zoom, la sélection et la proposition de détour laissent ces bornes intactes. Après application, le profil complet s’étend de 378,8 m à 1 269 m. Le contrôle vérifie les bornes après **Ctrl+Z**, **Ctrl+Y** et suppression du détour dans l’historique.

Une autre copie ne conserve qu’une altitude. L’essai vérifie que les altitudes des voies OBF complètent le profil sans modifier le GPX, puis ajoute un tronçon hors couverture pour contrôler l’absence d’interpolation entre les tronçons. Les contrôles incluent un dénivelé inférieur au mètre, une trace plate, une mesure isolée, un GPX sans altitude et un changement de parcours pendant la lecture des cartes.

## Modification d’une portion de GPX

Sur la [trace VTT d’Ariège](../vtt-ariege.gpx), l’évitement des gués a été activé uniquement du km 1,76 au km 4,12. [Voir la comparaison avant validation](portion-vtt.png) · [Ouvrir le GPX modifié](portion-vtt.gpx) · [Lire le roadbook modifié](portion-vtt.pdf)

| Mesure | Original | Après validation |
|---|---:|---:|
| Portion choisie | 2,36 km | 3,28 km |
| Trace complète | 11,57 km | 12,49 km |
| Points de trace | 543 | 566 |
| Gués cartographiés sur la trace | 3 | 2 |

Les 117 premiers points et les 327 derniers gardent les mêmes coordonnées et altitudes. Les deux gués extérieurs à la sélection se trouvent toujours sur la trace. La variante en enduro testée dans l’Hérault utilise les bornes 1,14 et 9,72 km et un passage intermédiaire. Les deux GPX exportés ont été relus et leurs indices de segments vérifiés.

Les tests Qt simulent la sélection sur la carte et sur le profil, le déplacement d’une borne et d’un passage, la comparaison, le refus d’un raccord trop éloigné, l’annulation, le rétablissement, la conservation de notes hors sélection et l’export dans un nouveau fichier. Un GPX à plusieurs tronçons vérifie la conservation des données hors sélection et le refus d’une modification à cheval sur une coupure.

Pour ouvrir la proposition VTT dans l’éditeur, depuis la racine du projet, utiliser la commande suivante.

```sh
./offroad-qt -p vtt --sans-gues --portion 1.76:4.12 demonstration/vtt-ariege.gpx
```

## Cartes et itinéraires

Les 13 empreintes SHA-256 correspondent aux [OBF de référence du 1er décembre](../occitanie.md). Pour chaque ligne, le binaire natif n’a reçu que le fichier du département. Les points sont ceux du [tableau des cas d’essai](../../qt/occitanie.tsv). Chaque GPX calculé a été relu par le lecteur C++ et par le lecteur indépendant du roadbook existant. Les 26 exports ont conservé leur profil et leur géométrie à moins d’un mètre de différence de longueur cumulée.

Les valeurs Java viennent des mesures de départ, conservées dans le projet. Les distances sont en kilomètres. Les colonnes de comparaison sont arrondies à 10 m. Elles coïncident dans 23 cas sur 26. Une égalité de distance ne suffit pas à démontrer l’identité des tracés.

| Département | VTT Qt | VTT Java | Enduro Qt | Enduro Java |
|---|---:|---:|---:|---:|
| Ariège | 11,57 | 11,57 | 12,91 | 12,91 |
| Aude | 6,29 | 6,29 | **7,05** | 6,91 |
| Aveyron | 9,28 | 9,28 | 12,58 | 12,58 |
| Gard | 5,57 | 5,57 | **8,35** | 8,36 |
| Gers | 7,21 | 7,21 | 7,41 | 7,41 |
| Haute-Garonne | 5,07 | 5,07 | 22,68 | 22,68 |
| Hautes-Pyrénées | 9,07 | 9,07 | 10,51 | 10,51 |
| Hérault | 14,55 | 14,55 | 23,32 | 23,32 |
| Lot | **11,33** | 11,30 | 25,79 | 25,79 |
| Lozère | 8,48 | 8,48 | 9,98 | 9,98 |
| Pyrénées-Orientales | 6,95 | 6,95 | 8,72 | 8,72 |
| Tarn | 8,21 | 8,21 | 9,27 | 9,27 |
| Tarn-et-Garonne | 6,58 | 6,58 | 7,66 | 7,66 |

## Traces de démonstration

Pour les quatre fichiers disposant d’une référence GPX complète, la comparaison associe les points de trace successifs après retrait des doublons consécutifs de position. La référence VTT sans gués contient deux fois la position finale. L’écart maximal ci-dessous porte sur les coordonnées écrites dans les GPX, après arrondi à sept décimales. Il ne mesure pas la précision réelle des cartes ou d’un GPS.

| Cas | Distance Qt | Points du GPX Qt | Écart maximal | Fichiers natifs |
|---|---:|---:|---:|---|
| Ariège, VTT, trois gués cartographiés | 11,57 km | 543 | 1,2 cm | [GPX](vtt-ariege.gpx) · [PDF](vtt-ariege.pdf) |
| Ariège, VTT avec évitement, aucun gué cartographié | 12,50 km | 531 | 1,2 cm | [GPX](vtt-ariege-sans-gues.gpx) · [PDF](vtt-ariege-sans-gues.pdf) |
| Hérault, enduro moto | 23,32 km | 1 042 | 2,0 cm | [GPX](enduro-herault.gpx) · [PDF](enduro-herault.pdf) |
| Toulouse, voiture avec étape | 4,85 km | 294 | 3,5 cm | [GPX](toulouse.gpx) · [PDF](toulouse.pdf) |

Ces écarts sont arrondis au millimètre supérieur. Les segments, les consignes et le dénivelé brut peuvent varier. En Ariège avec évitement, le cumul natif donne environ 1 149 m de montée contre 1 152 m sur la référence.

En enduro dans l’Hérault, l’accès moto est à vérifier en particulier sur 9,19 km. Les deux points demandés se trouvent à 237 et 94 m du réseau retenu. En Ariège, la destination est à 117 m. Les traits de raccord restent hors de la trace exportée. Ces parcours sont des essais techniques sans vérification sur place. Vérifier les restrictions et panneaux pour l’ensemble d’une sortie moto.

## Autres contrôles de la première version

- Qt Test a rapporté 93 réussites, zéro échec et zéro cas ignoré, dans le dossier de développement puis dans une copie reconstruite à partir du paquet. Le contrôle distinct des textures OpenGL a réussi dans les deux cas. L’archive est accompagnée d’une empreinte SHA-256 dans le dossier `paquets/`.
- La fermeture de la fenêtre pendant un glissement a été vérifiée avant le relâchement du bouton. La carte abandonne le geste avant que Qt ne désactive la fenêtre. La suite complète a aussi réussi avec AddressSanitizer et UndefinedBehaviorSanitizer, détection des fuites désactivée.
- Le trajet voiture entre Toulouse et Montauban mesure 52,73 km. Le calcul en enduro donne 61,64 km, contre 63,81 km dans la comparaison Java. Sans la carte de Tarn-et-Garonne, la destination est refusée.
- Toulouse–Saint-Gaudens mesure 96,06 km en voiture. La référence Java annonçait 96,09 km.
- Les sept profils ont été essayés dans la fenêtre. Les tests Qt couvrent aussi les clics, le déplacement d’un repère, le zoom sous le pointeur, les étapes, la boucle, le changement de profil, l’annulation du calcul, le glisser-déposer GPX et les notes du roadbook.
- Les captures PNG proviennent du greffon Qt hors écran avec Breeze. Le contrôle à 900 × 600 vérifie notamment que le message d’accès ne recouvre pas les statistiques. L’affichage dans une session Wayland réelle, l’impression sur papier et l’ouverture du GPX dans OsmAnd sur un téléphone restent à contrôler.
- Un ZIP de test a été constitué avec la vraie carte d’Ariège. L’extraction conserve les octets, refuse une archive altérée, respecte une annulation et protège le fichier déjà installé. Le téléchargement HTTPS depuis la fenêtre n’a pas été essayé en ligne.
- L’archive a été extraite dans un chemin contenant des espaces. Le binaire autonome a calculé et exporté un parcours avec un répertoire personnel isolé, un chemin de commandes vide et aucun JDK utilisable par les variables d’environnement. La recompilation à partir des sources extraites a produit un GPX, un relevé JSON et une capture PNG identiques octet pour octet. La configuration KDE a été vérifiée uniquement dans un répertoire XDG temporaire.

## Refaire les essais

Depuis le dossier de développement, avec les cartes affichées dans **Ctrl+G**, utiliser un répertoire de résultats neuf. Les tests automatisés recherchent les OBF dans `~/.OffRoad/maps/`.

```sh
make test-qt
QT_QPA_PLATFORM=offscreen qt/build/offroad-testedit
QT_QPA_PLATFORM=offscreen qt/build/offroad-testworkshop
./qt/build/offroad-testtexture
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests traceDirection trailClasses trailAccess trailLegendMap trailRoute trailPreferences trailRulesDuringDrag earlyOptions
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests pointedProfiles privateRouting privateMap privateGesture dragGapMessages
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests openGLRequired animatedZoom rapidZoom zoomInterruptions
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests occitanie references multiLeg
mkdir essais-qt
./offroad-qt --capture essais-qt/foix.png --sans-gues 42.963,1.606 42.918,1.582
./offroad-qt --gpx essais-qt/foix.gpx --pdf essais-qt/foix.pdf --sans-gues 42.963,1.606 42.918,1.582
./offroad-qt -p enduro --info --gpx essais-qt/salagou.gpx 43.6541,3.333 43.6628,3.379
```
