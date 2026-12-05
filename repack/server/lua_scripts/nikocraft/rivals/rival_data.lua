--[[
    NikoCraft rivals: what rival roaming bots (and your hired bots) say. Add lines freely; `.reload eluna`.
    Placeholders: {player} you, {bot} the rival, {botkills} times it killed you, {playerkills} times you
    killed it, {score} "botkills-playerkills", {zone} where you are, {rival} the rival (for your hired bots)
]]

NikoRivals = NikoRivals or {}
local D = {}
NikoRivals.Data = D

-- A rival spots you. By who's ahead, then mood.
D.Sighting = {
    ahead = { -- the bot has killed you more often
        cheerful = {
            "Oh hey, {player}! Back for another lesson?",
            "{player}! Always a pleasure. For me, anyway. {score}!",
            "Look who it is! Want to make it {botkills} wins for me?",
            "Hi {player}! I was hoping I'd run into you again.",
        },
        easygoing = {
            "{player}. We meet again.",
            "Still {score}, {player}. Want to change that?",
            "You again. Careful, I'm still ahead.",
            "Thought I recognized you, {player}.",
        },
        grumpy = {
            "You. Again. Didn't you learn last time?",
            "{player}. {score}. Do the math.",
            "Ugh, it's the {player} who keeps losing to me.",
            "Back for more, {player}? Fine by me.",
        },
    },
    behind = { -- you have killed the bot more often
        cheerful = {
            "{player}! I've been practising, you know. Rematch?",
            "It's {score}, but today's my day, {player}!",
            "Ooh, {player}. This time I'm ready for you!",
        },
        easygoing = {
            "{player}. I haven't forgotten.",
            "{score}. Not for long, {player}.",
            "There you are. I owe you one.",
        },
        grumpy = {
            "YOU. I've been looking for you, {player}.",
            "{player}... I still remember {zone}. Last time won't happen again.",
            "Smug little... {score}, my foot. Come here.",
            "Every time I respawn, I think of you, {player}.",
        },
    },
    even = {
        cheerful = {
            "{player}! It's {score}. Tiebreaker?",
            "Dead even, {player}! Let's settle it!",
        },
        easygoing = {
            "{score}, {player}. Time to settle this.",
            "We're even, {player}. Not for long.",
        },
        grumpy = {
            "Even. I hate even. Let's fix that, {player}.",
            "{score}. One of us is going to the graveyard today.",
        },
    },
}

-- Nemesis sightings (yelled)
D.Nemesis = {
    "{player}! I KNEW I'd find you here!",
    "Everyone stay back - {player} is MINE!",
    "{player}! {botkills} to {playerkills}! Let's add another!",
    "There you are, {player}! I've been waiting!",
    "{player}! Our story isn't over!",
    "Not you again... I mean... COME ON THEN, {player}!",
}

-- The rival killed you. By mood.
D.Gloat = {
    cheerful = {
        "Good fight, {player}! {score} for me!",
        "Haha! Better luck next time, {player}!",
        "That's {botkills}! I'm keeping count, you know.",
        "Don't be sad, {player}. You almost had me!",
    },
    easygoing = {
        "{score}. See you around, {player}.",
        "Nothing personal, {player}.",
        "That's another one for me.",
        "Get up when you're ready. I'll be around.",
    },
    grumpy = {
        "Stay down, {player}.",
        "{score}. Pathetic.",
        "And THAT is why you don't mess with me.",
        "Go cry to your spirit healer, {player}.",
    },
}

-- First time the bot kills you
D.FirstBlood = {
    "Nothing personal, {player}. Well... maybe a little.",
    "Remember my name, {player}. You'll be seeing me again.",
    "First blood to me, {player}!",
    "Hope you enjoyed that, {player}. I know I did.",
}

-- You killed the rival (its last words). By mood.
D.Revenge = {
    cheerful = {
        "Okay, that one was good! Rematch soon, {player}!",
        "Argh! You got me, {player}! It's {score} now!",
        "Next time, {player}! Next time!",
    },
    easygoing = {
        "This isn't over, {player}.",
        "{score}... I'll remember that.",
        "Lucky shot, {player}.",
    },
    grumpy = {
        "I'll be back for you, {player}!",
        "You'll pay for that, {player}. Mark my words.",
        "{score}?! This isn't over!",
        "Enjoy it while it lasts, {player}...",
    },
}

-- First time you kill the bot
D.FirstLoss = {
    "Who... who ARE you? I'll find out, {player}.",
    "You haven't seen the last of me, {player}!",
    "I won't forget your face, {player}.",
}

-- Your hired bots, when a rival shows up / after a fight
D.Warn = {
    "Heads up, {player} - that's {rival}. The one with the grudge.",
    "Oh no. {rival} again.",
    "{rival}'s here. Watch your back.",
    "Look who it is. {rival}. Want me to handle it?",
    "Careful, {rival} is close. We've got history.",
    "{rival} at your six! That's the one who's been after you.",
}
D.OurWin = {
    "Ha! Take that, {rival}!",
    "That's what you get, {rival}!",
    "{rival} won't forget that one.",
    "One more for the scoreboard!",
}
D.OurLoss = {
    "We'll get {rival} next time.",
    "{rival} again... I'm starting to take this personally.",
    "Ugh, {rival}. Let's get revenge.",
    "Don't worry, {player}. {rival}'s luck will run out.",
}
