# mod-reagent-bank-account
## AzerothCore Module

This module adds a reagent bank similar to later WoW expansions. This bank can free bag space by holding crafting reagents for players.
It has been modified to include account-wide capabilities (enabled by default, can disable in mod config file)

This mod has been forked by many and improved over the years:

https://github.com/ZhengPeiRu21/mod-reagent-bank

https://github.com/SoulSeekkor/mod-reagent-bank-account

https://github.com/Brian-Aldridge/mod-reagent-bank-account-deprecated

AI DISCLOSURE: Some commits I have made to my fork have been guided by Claude. Before anybody gets too worked up, I'd just like to state some observations I've made from using the reagent banker module extensively in a several-hundred-hour Individual Progression playthrough:

- The original version by ZhengPeiRu21 has not been worked on in many years. Its presentation in the NPC dialogue window is not elegant. It will also just straight up crash the worldserver if you have too many items inside it.
- The account-wide SoulSeekkor fork included nice additions, but has also since been abandoned several years ago
- The Brian-Aldridge fork made some very nice improvements to the mod in how it presents itself to the player, but is not without its own issues (see my commits, there was an item deletion bug!). This fork seems to also have been deprecated.

Quite honestly, the Brian-Aldridge fork is _almost_ perfect, were it not for the item deletion bug and another weird oddity. I only set out to fix the bugs that I _know_ this mod has, and tested my changes extensively to make sure it worked and didn't break anything else.

---

## Features

- One-click button to deposit all reagents
- Auto-sorting of reagents into categories
- No storage limits
- Account-wide storage (all characters on the same account share the reagent bank)
- Withdraw reagents in stack sizes or all at once
- Supports all trade goods and gems (except unique items)
- NPC banker with gossip menu for deposit/withdrawal
- Configurable via `mod_reagent_bank_account.conf`
- Safe SQL table creation and updates
- Compatible with AzerothCore's module system
- Automatic SQL import on initial setup

---

## Installation

1. **Clone or download this module** into your `modules` directory:
    ```
    git clone https://github.com/PurpleTonberry/mod-reagent-bank-account.git
    ```
2. **Rebuild your core** to include the module.

3. **Add the NPC in-game:**
- Spawn the NPC in your world as needed:
   ```
   .npc add 290011
   ```

---

## Usage

- Talk to the Reagent Banker NPC (`Ling`) to deposit or withdraw reagents.
- Use the "Deposit All Reagents" button to move all reagents from your bags to the account-wide bank.
- Withdraw reagents as needed; items are sorted by category.

---

## Screenshots

<img width="601" height="754" alt="ling1" src="https://github.com/user-attachments/assets/03ee99e6-7dcb-4c9f-a2bd-2a1d141fe479" />
<img width="601" height="754" alt="ling2" src="https://github.com/user-attachments/assets/be79c78c-17d5-4e99-81c6-94752fbf1e10" />

---

## Credits

Original module by [ZhengPeiRu21](https://github.com/ZhengPeiRu21/mod-reagent-bank)  
Account-wide adaptation and improvements by community contributors.
