# Éditer une trace GPX à la souris et au clavier

Ouvrez un fichier avec **Ctrl+O** ou déposez-le sur la fenêtre. Passez en plein écran avec **F11**. Pour voir la carte seule, tapez **Maj+F11**, puis **F** pour cadrer si nécessaire. **Maj+F11** ou **Échap** rétablit l’interface et la sélection. Avec **Maj+A**, la trace et les pistes passent de 80 % à 50 % d’opacité pour laisser voir le fond de carte. Répétez le raccourci pour retrouver l’affichage normal. Vous pouvez agir directement sur le tracé. **Détails** ou **Ctrl+T** affiche la liste des points et les commandes avancées. Pour dessiner un premier parcours, utilisez **Ctrl+T** sur une carte vide.

L’espace de travail vise les écrans de **1 600 × 1 200** à **3 840 × 2 160**. La liste à gauche, la carte, le profil et les champs à droite suivent la même sélection. Tirez la séparation au-dessus du profil pour lui donner plus de hauteur. L’historique s’ouvre sous les propriétés. **Ctrl+H** le masque ou le rappelle.

**F8** présente les commandes, les gestes et les raccourcis. Tapez par exemple `scinder` puis choisissez une ligne et appuyez sur **Entrée**. Un clic droit sur la carte, la liste ou le profil donne accès aux actions à cet endroit. Dépliez **Détails** pour avoir tous les raccourcis. Les gestes de la carte fonctionnent également avec les détails repliés. Dans un champ de texte, validez d’abord votre saisie.

**Maj+F8** ouvre le guide hors ligne. Le chapitre [Projets et variantes](atelier.md) propose des exercices autour de Foix. Il explique aussi le copier-coller entre GPX, la sélection multiple, le téléchargement du relief et le choix des couleurs de la trace.

## Les gestes de tous les jours

| Ce que vous saisissez | Ce qui se passe |
|---|---|
| Le trait | Appuyez, puis tirez vers le chemin voulu. Le détour en vert suit la souris. Relâchez pour appliquer le dernier tracé valide. En cas d’échec complet, la trace reste intacte. |
| Le cercle blanc | Cliquez sur la ligne pour le faire apparaître. Tirez-le pour déplacer un seul relevé GPS. Les liaisons immédiates deviennent manuelles. **Tous les points** affiche les autres poignées, espacées selon le zoom. |
| Le losange P1, P2… | Déplacez-le pour modifier un passage imposé. Le calcul se limite aux raccords voisins et respecte les autres passages. |
| Les étiquettes A et B | Faites-les coulisser sur la trace. Elles délimitent la sélection sans déplacer un relevé GPS. |
| L’étoile d’un repère libre | Cliquez pour modifier sa fiche ou glissez-la pour la déplacer indépendamment. Le menu **Passer par ici en gardant le repère** propose un détour. |
| Le fond de carte | Cliquez pour libérer la sélection ou glissez pour déplacer la carte. **Maj+glisser** déplace aussi la carte depuis le trait. |

**Ctrl+glisser** sur la ligne recalcule même depuis un cercle. **Ctrl+clic** sans déplacement insère un relevé. **Échap** pendant le geste annule celui-ci. Une retouche validée correspond à une modification dans l’historique. Le cadenas suspend le glissement des points et de la trace.

### Fixer deux limites

1. Cliquez sur le début du passage à modifier, puis faites **Maj+clic** sur la fin. Les bornes apparaissent dans le sens du trajet. Vous pouvez aussi balayer la portion sur le profil d’altitude ou utiliser les champs de numéro à droite.
2. Ajustez **A** ou **B** en tirant l’étiquette. Lors d’un aller-retour, utilisez le menu du clic droit **Choisir à ce croisement**, avec sens et kilométrage, ou le profil du bas.
3. Tirez la ligne entre les bornes. L’extérieur reste intact. Une étape imposée peut encore limiter le calcul à sa liaison voisine. Sur plusieurs plages, le glissement traite celle qui contient la prise.
4. Appuyez sur **Ctrl+T** pour replier les détails. Les limites restent utilisables. Quand la géométrie change, B peut changer de numéro sans bouger sur la carte. **Échap** libère les limites. Un clic simple sur un autre endroit du trait commence une nouvelle sélection.

Sans bornes fixées, le logiciel choisit deux raccords locaux selon le profil et le zoom. Un glissement réussi crée un passage. OffRoad conserve les raccords du geste pour faciliter les retouches suivantes.

### Retirer une étape ou effacer une boucle

Sur `demonstration/qt/boucle-foix.gpx`, dans **Détails → Points**, saisissez **410** et **697**, puis **F6** et **C**. Cliquez sur le losange **P1** au nº **544**. Survolez **Retirer le passage** pour essayer la nouvelle liaison. Cliquez sur ce bouton, sur le petit **−** ou appuyez sur **Suppr**. Avec la carte d’Ariège de décembre 2026 et les choix VTT initiaux, le tronçon passe de **7,10 à 2,09 km**. La boucle passe de **24,46 à 19,45 km**. Le gain atteint **5,01 km**.

- Pour retirer la contrainte en conservant exactement le dessin, choisissez **Libérer sans recalcul**. Un clic sur un relevé puis **Imposer ce passage** réalise l’opération inverse dans OffRoad.
- Pour refaire le trajet sans une étape, utilisez **Retirer le passage**. Si des portions manuelles, des relevés GPS ou un autre profil sont concernés, contrôlez l’aperçu et validez avec **Ctrl+Entrée**.
- Pour raccourcir un GPX sans étape identifiable, délimitez la portion puis tapez **S**. Si le départ et le retour du détour coïncident au même carrefour, choisissez les deux occurrences sur le profil.
- Pour restaurer exactement le dessin antérieur, tapez **Ctrl+Z**. Quand son historique est disponible, un clic droit sur une retouche propose **Rétablir le tracé précédent ici**. Les modifications liées sont signalées avant une suppression en cascade.
- Pour retirer des relevés précis, sélectionnez-les puis utilisez **Suppr**. Sur une seule plage, les bornes sont aussi retirées et les voisins sont reliés en ligne droite. **Maj+Suppr** laisse une coupure.

## Essai en Ariège

Depuis le dossier du programme, lancez la commande suivante. Installez la carte d’Ariège avec **Ctrl+G** si vous voulez recalculer les chemins.

```sh
./offroad-qt demonstration/vtt-ariege.gpx
```

1. Appuyez sur **F11**, puis **Ctrl+T**. Glissez sur le profil du km 1,75 au km 4,12. Affinez à droite avec les points **116** et **216**. Les 101 points de cette plage sont surlignés. **C** cadre la partie orange.
2. Appuyez sur **F6** puis **Maj+R**. Gardez **Plage sélectionnée**, cochez **Éviter les gués** et cliquez sur **Prévisualiser**. Appuyez de nouveau sur **C** pour voir les deux variantes. Maintenez **Espace** ou **Voir l’original** pour comparer le tracé initial avec la proposition verte. **Ctrl+Entrée** applique le détour. **Ctrl+Z** l’annule et **Ctrl+Y** le rétablit.
3. Pour imposer un passage à la souris, maintenez **Ctrl** et tirez la ligne bleue vers un autre chemin. Le relâchement du bouton gauche applique directement le dernier trajet valide. **Échap** pendant le geste l’abandonne. **Ctrl+S** exporte une copie.

Pour essayer la découpe, revenez au GPX initial avec **Ctrl+Z**. Tapez **Ctrl+J**, `196`, **Entrée**, puis **Alt+→**. L’onglet **Tronçons** contient deux lignes. Cliquez sur la première, choisissez **F6** ou **F7**, puis **Ctrl+Alt+J** pour calculer le raccord au second tronçon. **J** propose une liaison directe.

## Choisir les points

Un **point** est une position du GPX. Une **étape** sert de passage au calcul. Un **tronçon** est une suite continue de points entre deux coupures. Une **section** est une partie du tronçon parcourue avec le même profil. Un **repère** libre, par exemple un refuge ou une source, reste à ses coordonnées quand on modifie la trace.

| Besoin | Geste à la souris | Clavier |
|---|---|---|
| Choisir un point | Cliquer sur la carte, le profil ou la ligne dans **Points** | **V** reprend la sélection, puis **↑** ou **↓** dans la liste |
| Retrouver un passage à un croisement | Cliquer sur le profil à la bonne distance ou dans la liste à gauche | **Ctrl+J** puis `196`, `3,5 km` ou `3500 m` et **Entrée** |
| Sélectionner une plage | Glisser sur le profil ou cliquer puis **Maj+clic** sur la carte, la liste ou le profil | **Maj+↑** ou **Maj+↓** dans la liste |
| Sélectionner des plages disjointes | Glisser depuis le fond de la carte. Le bouton **Rectangle** et son menu permettent de travailler sans modificateur | **Ctrl** remplace, **Ctrl+Maj** ajoute, **Ctrl+Alt** soustrait, **U** fixe l’outil |
| Ajuster les bornes | Tirer les étiquettes A et B ou modifier les deux numéros à droite | Saisir les numéros puis **Entrée** |
| Sélectionner le tronçon entier | Cliquer sur sa ligne dans **Tronçons** | **Ctrl+A** |
| Cadrer la sélection ou toute la trace | Cliquer sur **Cadrer** à droite ou sur le bouton de cadrage de la carte | **C** ou **F** |
| Comparer les variantes avant validation | **Cadrer**, puis maintenir **Voir l’original** | **C**, puis maintenir **Espace** sur la carte |
| Déplacer la carte | Glisser sur le fond, ou **Maj+glisser** sur la ligne | **+** et **−** règlent le zoom |
| Abandonner une action, réduire une plage à un point, quitter | **Annuler**, clic sur un point ou croix du panneau | **Échap** par étapes, **Ctrl+T** pour replier les détails |

Chaque plage reste dans un seul tronçon. Quand il y en a plusieurs, choisissez celle à ajuster dans la liste de droite. Le choix des numéros laisse les autres plages en place. Le profil du bas garde les hauteurs minimale et maximale du parcours entier, y compris pendant le zoom. Les mesures de la plage s’affichent à droite. Les pointillés et le signe **≈** indiquent une estimation.

## Modifier ou dessiner

| Besoin | Geste à la souris | Clavier |
|---|---|---|
| Déplacer exactement un point | Cliquer sur le relevé et glisser son cercle blanc, ou saisir latitude et longitude à droite | **M** puis clic, ou **Entrée** après les coordonnées |
| Nommer un point, corriger ou retirer son altitude | **Actions → Nom et altitude** dans **Points** | **F2** |
| Insérer un point sans calcul | **Ctrl+clic** sur le trait ou après le point actif. Le clic droit sur la ligne permet aussi d’insérer à la projection exacte | **D**, **I**, clic, **Ctrl+Entrée** |
| Insérer plusieurs passages | **Insérer avant** ou **Insérer après** puis cliquer dans l’ordre du trajet | **Maj+I** ou **I** |
| Prolonger la fin ou le début | **Prolonger** pour la fin. Pour le début, **Tronçons → Actions → Prolonger au début** | **E**, ou **Maj+I** sur le premier point |
| Dessiner un tronçon indépendant | Cliquer sur **Tronçon**, puis sur la carte | **N** |
| Placer un lieu connu pendant le dessin | Choisir le résultat d’une recherche ou un favori. Le nom accompagne le point | **Ctrl+K**, texte ou coordonnées, **Entrée** |
| Corriger les derniers clics | Flèches au-dessus de la liste | **Ctrl+Z**, **Ctrl+Y** |
| Réordonner | Glisser une ligne dans **Points** ou **Tronçons** | **Alt+↑** ou **Alt+↓** |
| Supprimer le point, la plage, la section ou le tronçon choisi | Corbeille ou **Supprimer** | **Suppr** |
| Supprimer en gardant les coupures | **Retirer sans relier** ou **Suppr** avec plusieurs plages | **Maj+Suppr** |
| Copier ou couper les plages | **Copier** à droite conserve un tronçon par plage | **Ctrl+C** ou **Ctrl+X** |
| Coller dans un autre GPX | Ouvrir le GPX avec **Ctrl+Alt+O** ou l’activer dans **Comparer** | **Ctrl+V** insère ou remplace, **Ctrl+Maj+V** ajoute en tronçons séparés |
| Garder uniquement la plage | **Garder la plage** à droite | **Ctrl+Maj+K** |

Choisissez **Ligne droite** avec **D** pour dessiner librement ou sélectionnez un profil pour suivre le réseau. **Ctrl+Entrée** termine la saisie. Avec un calcul, contrôlez la proposition verte, puis validez à nouveau avec **Ctrl+Entrée**. **Échap** revient aux clics du dessin depuis l’aperçu. Une deuxième pression abandonne le dessin.

Dans **Points**, le bouton **Étapes** isole les passages, les changements de profil et les points nommés. Sur la carte, le losange recalcule le trajet et le cercle corrige le relevé, quel que soit le filtre de la liste.

## Découper, joindre et réunir des GPX

| Besoin | Geste à la souris | Clavier |
|---|---|---|
| Retirer le début ou la fin du parcours en gardant la borne | **Couper avant** ou **Couper après** à droite | **Ctrl+←** ou **Ctrl+→** |
| Créer une coupure en conservant les points des deux côtés | **Scinder avant** ou **Scinder après** | **Alt+←** ou **Alt+→** |
| Relier directement deux tronçons voisins | **Joindre avant** ou **Joindre après** | **Maj+J** ou **J** |
| Relier deux tronçons en suivant les chemins | Choisir le profil puis **Routage → Raccorder au tronçon suivant** | **Ctrl+Alt+J** |
| Inverser le sens | **Inverser tronçon** à droite ou **Outils → Inverser toute la trace** | **Ctrl+I** ou **Ctrl+Maj+R** |
| Fermer un tronçon en ligne droite | **Tronçons → Actions → Fermer en ligne droite** | **L** |
| Déplacer le départ d’une boucle fermée | Clic droit sur le nouveau départ puis **Actions sur ce point → Commencer la boucle ici** | **B** |
| Raccourcir l’ordre de visite | **Tronçons** ou **Profils → Actions → Optimiser l’ordre des points** | **Ctrl+Maj+T** |
| Réunir deux fichiers | **Outils → Ajouter un GPX à cette trace** ou **Ajouter cette trace à un GPX** pour inverser l’ordre | **Ctrl+Maj+O** ajoute le fichier en fin de parcours |
| Repartir de zéro | **Outils → Effacer le parcours** | **Ctrl+Z** pour revenir |

**Exemple de coupe.** Sur la trace VTT d’Ariège, sélectionnez les points 165 à 211. **Couper avant** propose de partir du point 165. Les 164 premiers points sont à retirer. La carte montre cette partie en tirets orange et la surligne sur le profil. Le trait vert et ses cercles blancs indiquent les points conservés. Le panneau de droite précise le nombre de points et la distance de chaque partie.

Maintenez **Espace** sur la carte pour revoir l’original. **Échap** revient à la sélection. **Appliquer la coupe** ou **Ctrl+Entrée** valide et réactive les poignées. Les 47 points sélectionnés sont désormais numérotés de 1 à 47. Vous pouvez enchaîner **Couper après** pour vous arrêter au dernier de ces points. Pour obtenir directement ce seul extrait, utilisez **Garder la plage**. **Ctrl+Z** annule chaque coupe et rétablit la sélection précédente.

Une coupure enlève la liaison entre deux points. Elle ne contribue plus à la distance. Les GPX réunis conservent leurs tronçons séparés jusqu’à une jonction explicite. Une inversion change la géométrie et retire les consignes devenues inadaptées. Vérifiez le nouveau sens et recalculez si nécessaire. L’optimisation conserve les extrémités et cherche un ordre de visite plus court à vol d’oiseau dans une seule section. Comparez le résultat sur le réseau avant validation.

## Recalculer sur les chemins

| Besoin | Geste à la souris | Clavier |
|---|---|---|
| Choisir la liaison | Liste en haut. Le profil vélo reste disponible dans cette liste | **F6** VTT, **F7** Moto, **Maj+F3** Rando pédestre, **D** ligne droite |
| Adapter un GPX à un autre usage | Profil et **Chemins autorisés** dans le volet droit, puis **Recalculer toute la trace**. Régler la priorité entre longueur et forme | **Ctrl+Alt+R** |
| Raccourcir une portion | **Raccourcir** recherche une liaison plus courte par les chemins autorisés pour le profil | **S** |
| Interdire une voie aux calculs à venir | Clic droit sur le chemin, **Exclure cette voie** | **Ctrl+Alt+B** pour gérer les exclusions |
| Remplacer la plage par un autre itinéraire | **Recalculer** après avoir choisi les deux bornes et le profil | **R** |
| Changer de profil avant ou après un point | **Routage → Choisir la portion et le profil**. Sélectionner la portée et les évitements | **Maj+R** ou **R** sur un point isolé |
| Conserver le dessin d’une trace enregistrée autant que possible | **Rattacher**, puis régler l’écart maximal aux voies | **A** |
| Imposer plusieurs passages entre deux bornes | **Passages A–B** sur la carte, puis placer les passages | **Ctrl+E** reprend une plage déjà sélectionnée |
| Imposer un passage en temps réel | Tirer le trait entre les cercles ou **Ctrl+glisser** sur la trace, y compris sur un cercle | **Échap** pendant le geste, **Ctrl+Z** une fois relâché |
| Vérifier une section sur un parcours mixte | Onglet **Profils**, choisir la section puis la liaison et **Recalculer** | **R** pour la section sélectionnée |
| Vérifier les catégories de chemins | **Légende** sur la carte ou **Routage → Choisir les chemins autorisés** | **Ctrl+Maj+L** affiche ou masque la légende |

**Recalculer** recherche un itinéraire entre les bornes. Avec **Maj+R**, choisissez le point voisin, l’étape voisine, le début ou la fin du tronçon, la plage, le tronçon entier ou l’ensemble des tronçons. Vous pouvez aussi saisir deux numéros. Décochez **Garder les étapes intermédiaires** pour laisser le moteur choisir librement entre les deux bornes. Les réglages de cette boîte s’appliquent au calcul demandé.

**Rattacher** recherche les voies compatibles qui suivent la géométrie enregistrée. L’écart par défaut est de 30 m. L’aperçu indique les distances d’origine rattachées et celles conservées hors réseau. Sur des voies parallèles ou superposées, contrôlez les correspondances avant validation. Les points recalculés peuvent changer de position et perdre leurs mesures GPS. Le logiciel n’invente pas d’horodatage.

Le calcul ordinaire évite les accès privés. Seul un détour en tirant la trace permet au moteur d’emprunter une voie privée. Les hachures rouges signalent les données d’accès disponibles. Une catégorie décochée ou une voie exclue reste interdite à ce geste. Un tracé à main levée ou une partie GPS conservée hors réseau ne bénéficie pas du contrôle des voies. Vérifiez les restrictions et la signalisation sur place.

## Repères, mesures et nettoyage

| Besoin | Geste à la souris | Clavier |
|---|---|---|
| Ajouter un repère libre | **Repère**, puis clic sur la carte ou choix d’un lieu | **P** puis clic ou **Ctrl+K** |
| Modifier ou déplacer un repère | Onglet **Repères**, glisser l’étoile ou cliquer sur **Modifier** | **F2** pour la fiche, **M** puis clic pour déplacer |
| Organiser les repères | **Outils → Groupes de repères** pour renommer, personnaliser, trier par nom ou date, retirer un groupe ou l’ensemble | **Suppr** retire le repère sélectionné |
| Alléger la carte | **Outils → Affichage** pour masquer les points ou les repères | |
| Mesurer à vol d’oiseau | Dessiner un nouveau tronçon en ligne droite. Lire la distance sous la liste et abandonner le dessin pour ne rien conserver | **D**, **N**, clics, **Échap** |
| Examiner une pente, une vitesse ou un revêtement | **Analyse**, survoler une courbe ou cliquer pour atteindre un point du parcours validé | **F9** |
| Nettoyer une trace enregistrée | **Filtre GPS**, choisir la plage, le tronçon ou la trace puis les critères | **G** |
| Obtenir les hauteurs même loin des chemins | Télécharger les dalles IGN dans **Relief** et prévisualiser le report | **Ctrl+Alt+M** |
| Lire la pente, le niveau VTT, le revêtement ou les accès | Choisir le mode de couleur en haut | **Ctrl+Alt+C** |
| Compléter les altitudes manquantes | **Outils → Compléter les altitudes depuis la carte** quand une estimation est disponible | **Ctrl+Maj+E** |
| Modifier le nom, la description ou l’activité | **Outils → Informations de la trace** | **Ctrl+M** |

Les fiches de repères permettent de choisir groupe, visibilité, couleur, icône et forme, et de saisir une description, un commentaire et une adresse. Les repères libres sont des éléments GPX `wpt`. Les notes du roadbook restent séparées.

Le filtre combine espacement minimal, bornes d’altitude et de vitesse, et HDOP maximal, un indicateur de précision horizontale du GPS. Il ignore les mesures absentes. La vitesse peut être déduite des heures enregistrées. Sur une sélection, le filtre se limite par défaut aux plages sélectionnées. Ses bornes, les étapes et les points nommés sont protégés par défaut. Les raccourcis entre points conservés sont des liaisons droites. Vérifiez-les dans l’aperçu.

Le graphique de pente utilise une fenêtre d’environ 50 m. Les vitesses estimées sur les voies calculées sont signalées dans l’analyse. Les altitudes déduites des cartes locales restent à l’écran jusqu’à une demande explicite de les inscrire dans la copie.

## Conserver le résultat

| Besoin | Geste à la souris | Clavier |
|---|---|---|
| Retrouver un état ou retirer une modification | **Historique**, puis **Revenir ici** ou **Supprimer** | **Ctrl+H**, **Ctrl+Z**, **Ctrl+Y** |
| Comparer ou dupliquer un parcours | **Comparer**, puis **Variante** ou **Variante de l’aperçu** | **F10**, **Ctrl+Maj+D** |
| Conserver le projet et reprendre l’édition | **Projet**, puis enregistrer ou ouvrir un fichier `.orqt` | **Ctrl+Alt+P** pour enregistrer, **Ctrl+Maj+P** pour ouvrir |
| Exporter pour OsmAnd | **Exporter GPX** en haut de la fenêtre | **Ctrl+S** |
| Extraire une plage, une section ou un tronçon dans un autre fichier | **Exporter** à droite. Avec un point seul, le tronçon entier est exporté | **Ctrl+Alt+S** |
| Exporter la géométrie sans les consignes de guidage | **Outils → Exporter un GPX simplifié** | **Ctrl+Maj+S** |
| Annoter ou imprimer le roadbook A4 | **Roadbook** | **Ctrl+B** ou **Ctrl+P** |

Les fichiers ouverts, y compris les deux sources d’une réunion, sont protégés. Enregistrez le résultat sous un autre nom. L’export complet conserve les extensions utilisables et réindexe les étapes modifiées pour OsmAnd. Il peut contenir deux positions identiques à un changement de profil. L’export simplifié garde les points et repères sans les indications de routage. Pour réduire le nombre de points, utilisez le filtre avant l’export.

L’historique reste disponible pendant la session, y compris après fermeture de l’éditeur ou ouverture d’un autre GPX. Utilisez son menu pour changer de parcours. Supprimer une retouche retire ses dépendances et garde les retouches indépendantes que l’éditeur peut rejouer. Les opérations qui restructurent la trace peuvent dépendre de tout l’état précédent. Contrôlez les lignes surlignées avant de confirmer. Une suppression entière se rétablit avec **Ctrl+Z**. Avant de fermer le logiciel, enregistrez le projet pour conserver les historiques et exportez les GPX utiles.

## Références

Cette liste reprend les besoins d’édition du [planificateur OsmAnd](https://osmand.net/docs/user/plan-route/create-route/) et du [planificateur web](https://osmand.net/docs/user/web/planner/), ainsi que le [filtrage GPS et les opérations sur les traces](https://osmand.net/docs/user/map/tracks/track-context-menu/). OffRoad Qt prépare et exporte localement les parcours. Le guidage sur le terrain se fait dans l’application du téléphone. Voir aussi le [guide des cartes, du routage et de l’historique](README.md).
