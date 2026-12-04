---
title: Glossary
description: Game terms in English and German (C.E.O. and A IV Network$) and the technical words used on this site.
sidebar:
  order: 2
---

## Game terms

The German CD version uses German labels, the US version *C.E.O.* English ones. Where the German label is not
documented on this site yet, the column shows a dash.

| English (C.E.O.) | German (A IV Network$) | Meaning |
| --- | --- | --- |
| cash | BAR | money available right now |
| assets | AKTIVA | cash + land + buildings + vehicles + subsidiaries + shares |
| liabilities | VERBINDLICH | loans + income tax + wealth tax |
| equity | KAPITAL | assets minus liabilities |
| initial capital | Stammkapital | the company's original share capital |
| profit | Gewinn | income minus expenses |
| income tax | Ertragsteuer | half of the profit (+ 100 DM), fixed 1 April, paid 1 June |
| wealth tax, property tax | Vermögenssteuer | 5 % of land, buildings and subsidiaries |
| land | Liegenschaften | land you own |
| buildings, structures | Bauten | book value of what you built (stations, track, ...) |
| vehicles | Fahrzeuge | trains and buses |
| subsidiaries | Filialen | businesses you own (hotels, shops, offices, ...); also the bottom button to buy and sell them |
| shares | Aktien | stock you hold |
| Sales | Umsatz | bottom button: cash, debt, taxes, running figures |
| Report | Bericht | bottom button: balance sheet |
| Growth | Wachstum | bottom button: city statistics |
| Stock exchange | Börse | bottom button: buy and sell shares |
| Bank | Bank | bottom button: discount loans (interest up front, repaid in full at maturity); open Mon–Fri 9:00–16:59 |
| New game | Neues Spiel | *System* menu: start a scenario |
| Save game / Load game | Spiel sichern / Spiel laden | *System* menu: 10 save slots |
| Game speed | Spieltakt | *System* menu: speed slider (0–80) |
| message | Nachricht | advisor message box; stops the clock |
| map, scenario | Plan | a map in the *New game* list (*PLAN COMO*) |
| Train & Bus, Build, Project | – | the construction menus on the left |

## Technical words on this site

| Word | Meaning |
| --- | --- |
| tick | one pass of the game's main loop; 312 ticks = 1 game hour |
| unit (of money) | the game stores money in units of 10 DM |
| palette, bank | the 256 colours on screen; a `.COL` file holds 8 banks (complete palettes) |
| sprite, sprite sheet | small picture of a map element; sheets `T01`–`T08.X32` hold up to 64 each |
| DGROUP | the game's main data segment in memory, where most variables live |
| image offset | a position in the program file, counted after its header; used to name code locations |
| EMS | expanded memory, used by DOS programs to reach more than 1 MB |
| DOSBox Staging | a DOS emulator; its built-in web server lets tools read and write the game's memory |
| tick gate | a test patch that makes the original advance tick by tick under script control |
| vanilla | the unmodified game rules, without options or mods |
| clean room | describing the original's behaviour in our own words instead of copying its code |
