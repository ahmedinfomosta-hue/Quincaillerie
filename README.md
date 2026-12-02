# Gestion de Quincaillerie

Logiciel de gestion pour quincaillerie, développé en **langage C**. Il permet d'organiser l'inventaire par catégories et de suivre les ventes et les achats, avec une interface entièrement en français.

## Fonctionnalités

- **Gestion des catégories** : ajouter, modifier et supprimer des catégories de produits (outillage, plomberie, électricité, peinture, visserie, etc.)
- **Gestion de l'inventaire** : ajouter, modifier, supprimer et rechercher des produits, avec suivi des quantités en stock
- **Gestion des ventes** : enregistrement des ventes et mise à jour automatique du stock
- **Gestion des achats** : enregistrement des achats auprès des fournisseurs et réapprovisionnement du stock
- **Recherche** : recherche rapide d'un produit par nom ou par catégorie
- **Sauvegarde des données** : conservation des informations entre deux utilisations

## Technologies utilisées

- Langage : **C**
- Compilateur : GCC (MinGW) ou tout compilateur C compatible
- Plateforme : Windows

## Structure du projet

```
quincaillerie/
├── main.c            # Point d'entrée du programme
├── produits.c / .h   # Gestion des produits et de l'inventaire
├── categories.c / .h # Gestion des catégories
├── ventes.c / .h     # Gestion des ventes
├── achats.c / .h     # Gestion des achats
├── data/             # Fichiers de données
└── README.md
```

> Adaptez cette arborescence à la structure réelle de votre projet.

## Compilation

Avec GCC :

```bash
gcc main.c produits.c categories.c ventes.c achats.c -o quincaillerie.exe
```

## Utilisation

1. Compilez le programme (voir ci-dessus) ou lancez directement `quincaillerie.exe`.
2. Depuis le menu principal, choisissez l'opération souhaitée :
   - Gérer les catégories
   - Gérer l'inventaire
   - Enregistrer une vente
   - Enregistrer un achat
   - Quitter
3. Suivez les instructions affichées à l'écran.

## Installation

1. Décompressez l'archive `.zip` dans le dossier de votre choix.
2. Ouvrez le dossier et lancez `quincaillerie.exe`.

## Auteur

Projet réalisé par **[Votre nom]**, [année].

## Licence

Projet réalisé à des fins éducatives et professionnelles. Tous droits réservés.
