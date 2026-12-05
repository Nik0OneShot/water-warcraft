--[[
    NikoCraft companions: what your hired bots say, by personality.
    Add or change lines freely and apply with `.reload eluna`.

    Moods: cheerful, easygoing, grumpy.   Quirks: see Quirk below.
    Placeholders (lines with a placeholder that has no value right now are skipped):
      {owner} your name      {bot} the bot's name     {level} your level      {zone} zone / instance
      {boss} boss name       {firstboss} first boss you killed together    {lastboss} latest one
      {count} milestone number    {kills} {bosses} {quests} {hours} {days} bond history
      {bond} bond level name      {rank} skill rank name     {class} the bot's class
]]

NikoCompanions = NikoCompanions or {}
local D = {}
NikoCompanions.Data = D

-- First time you hire a bot, by its skill rank
D.Hire = {
    Casual = {
        "I'm still pretty new at this, but I learn fast. Ready when you are, {owner}!",
        "First real job! Don't worry, {owner}, I'll get better.",
        "Ready when you are. Bear with me while I learn the ropes.",
        "I've read all the training manuals. Mostly. Let's go!",
        "You won't regret this, {owner}. Probably.",
        "New {class}, reporting for duty! Point me at something.",
    },
    Seasoned = {
        "Ready when you are, {owner}. I've picked up a few tricks.",
        "I know my way around a fight. Lead on.",
        "Glad to be working, {owner}. Let's make some coin.",
    },
    Veteran = {
        "Good to meet you, {owner}. I've done this a few times.",
        "Seen a lot of battles. Happy to see a few more with you.",
        "A {class} with experience - you picked well, {owner}.",
    },
    Elite = {
        "You've hired one of the best, {owner}. Let's put that to use.",
        "Few things out there I haven't fought already. Lead the way.",
    },
    Gladiator = {
        "Gladiator, reporting for duty. Lead the way, {owner}.",
        "Whatever you're facing, it should be worried now.",
    },
}

-- Hiring a bot that already has a history with you, by mood
D.Rehire = {
    cheerful = {
        "{owner}! I was hoping you'd come back for me!",
        "The old team, back together! What are we doing first?",
        "Missed you, {owner}. Things got boring without you.",
        "Back in business! I kept my gear polished, just in case.",
    },
    easygoing = {
        "Good to see you again, {owner}. Where to?",
        "Back at it, then. I'm ready.",
        "Hey, {owner}. Picking up where we left off?",
        "Figured you'd be back. Let's go.",
    },
    grumpy = {
        "Oh, it's you again. Fine. Let's go.",
        "Took you long enough, {owner}.",
        "Back to work, I suppose. Try not to die this time.",
        "You again. Well, the pay's decent.",
    },
}

-- Being dismissed, by mood
D.Dismiss = {
    cheerful = {
        "Aww. Call me anytime, {owner}!",
        "It was fun! You know where to find me.",
        "Take care out there, {owner}!",
        "Already? Okay. Don't forget about me!",
    },
    easygoing = {
        "Alright. Call on me again sometime, {owner}.",
        "See you around.",
        "Fair enough. Good luck out there.",
        "Farewell, {owner}. It was a good run.",
    },
    grumpy = {
        "Fine. I didn't like you anyway. Much.",
        "Finally, some peace and quiet.",
        "Whatever. Don't come crying when you need a {class}.",
        "Hmph. You'll be back.",
    },
}

-- Being dismissed by someone the bot is close to (bond Close Friend or better)
D.DismissClose = {
    "After everything we've been through? ...Alright. I'll be here when you need me, {owner}.",
    "{days} days together. Don't be a stranger, {owner}.",
    "You know I've always got your back. Just call.",
    "Same place as always if you need me. Take care of yourself, {owner}.",
}

-- You level up, by mood
D.LevelUp = {
    cheerful = {
        "Ding! Level {level}! You're getting so strong, {owner}!",
        "Grats on {level}! This calls for a celebration!",
        "Level {level}! I knew you could do it!",
        "Woo! Level {level}! Next round's on me.",
        "Look at you, level {level}! Proud of you.",
        "Another level! The monsters should be scared now.",
    },
    easygoing = {
        "Grats on {level}.",
        "Ding. Nice one, {owner}.",
        "Level {level}, huh? Not bad at all.",
        "Gz! Feeling any stronger?",
        "Level {level}. We're getting somewhere.",
        "Nice, {level}. Keep it up.",
    },
    grumpy = {
        "Level {level}. About time.",
        "Grats, I guess. Now can we move on?",
        "Ding. Don't let it go to your head.",
        "Level {level}. Still can't dodge, though.",
        "Congratulations. Want a medal?",
        "{level}. Took you long enough.",
    },
}

-- Level 80
D.LevelMax = {
    "Level 80! We actually did it, {owner}!",
    "Max level. Every step of the way, together.",
    "80! Now the real fun begins. Heroics, raids, arenas...",
}

-- You died, by mood
D.OwnerDeath = {
    cheerful = {
        "Oh no, {owner}! Hang on, we'll fix this!",
        "Don't worry, it happens to the best of us!",
        "Get up, {owner}! We still need you!",
        "Ouch! You okay? ...Well, you will be.",
        "That one hit hard. You'll get 'em next time!",
    },
    easygoing = {
        "Oops.",
        "Well, that happened.",
        "We'll get them next time, {owner}.",
        "Run back, I'll hold the line. Sort of.",
        "Happens. Shake it off.",
        "Ouch. Spirit healer's that way.",
    },
    grumpy = {
        "Again? Really?",
        "Brilliant plan, {owner}. Truly.",
        "Did you try not dying?",
        "That makes {ownerdeaths} times, by the way. Not that I'm counting.",
        "I'm not carrying your corpse.",
        "And who's going to finish this fight? Me, apparently.",
    },
}

-- You were resurrected, by mood
D.Resurrect = {
    cheerful = { "Welcome back, {owner}!", "You're alive! Yay!", "There you are! Let's try that again." },
    easygoing = { "Welcome back.", "Good as new.", "Back on your feet. Let's go." },
    grumpy = { "Finally. Can we go now?", "Try to stay alive this time.", "Took your time getting back." },
}

-- The bot itself dies (its last words), by mood
D.BotDeath = {
    cheerful = { "I'll be fine... just need a little nap...", "Tell my mount I love it...", "Oops! My bad!", "I'll be right back, promise!" },
    easygoing = { "Ow...", "Well, that's not ideal.", "Could use a rez.", "I'll be back." },
    grumpy = { "Thanks for the heals. Oh wait.", "Ugh. Typical.", "This is your fault, {owner}.", "Not again..." },
}

-- A boss dies, by mood
D.BossKill = {
    cheerful = { "{boss} is down! We're amazing!", "Woohoo! Take that, {boss}!", "GG everyone! Loot time!", "Did you see that? We crushed {boss}!" },
    easygoing = { "{boss} down. Nice work.", "GG.", "That's {boss} sorted.", "Clean kill. On to the next." },
    grumpy = { "Finally. {boss} took forever.", "{boss} down. Better drop something good.", "That was sloppy, but fine.", "If that drops cloth again, I'm leaving." },
}

-- An elite dies (rare remark), by mood
D.EliteKill = {
    cheerful = { "Tough one! Nice teamwork!", "Got 'em!", "We make a great team!" },
    easygoing = { "That one had some fight in it.", "Down it goes.", "Nice." },
    grumpy = { "That one hit like a truck.", "Took long enough.", "Next time, you tank it." },
}

-- Entering a dungeon / battleground / arena, by mood
D.Dungeon = {
    cheerful = { "{zone}! I love this place!", "Ooh, {zone}. Stay close, everyone!", "Dungeon time! Let's clear it!", "{zone}... I hear the loot here is great." },
    easygoing = { "{zone}. Let's take it slow.", "Alright, {zone}. Everyone ready?", "Here we go. Watch the pulls.", "{zone}. Been a while." },
    grumpy = { "{zone}. Wonderful. Please don't pull everything at once.", "This place again.", "If anyone stands in fire, I'm not healing it.", "{zone}. Let's get this over with." },
}
D.Battleground = {
    cheerful = { "Battleground time! Let's win this!", "{zone}! For glory!", "Let's show them what we've got!" },
    easygoing = { "{zone}. Stick together and we'll be fine.", "Alright. Play the objectives.", "Let's do this." },
    grumpy = { "{zone}. Someone please guard a base for once.", "Here we go. Another round of chaos.", "Try not to fight on the road all game." },
}
D.Arena = {
    cheerful = { "Arena! I've been practising!", "Let's go! Focus their healer!", "Show time!" },
    easygoing = { "Stay near the pillars. Focus one target.", "Alright, let's be smart about this.", "Trinket the big stuff." },
    grumpy = { "Don't chase them around the pillar forever.", "Remember: interrupt the healer. Please.", "Let's make this quick." },
}

-- Entering a new zone (occasional), by mood
D.Zone = {
    cheerful = { "{zone}! Look at this place!", "Ooh, {zone}. I like it here.", "{zone}! New adventures!" },
    easygoing = { "{zone}, huh.", "So this is {zone}.", "{zone}. Nice enough." },
    grumpy = { "{zone}. Can't say I missed it.", "Ugh, {zone}.", "{zone}. Watch out for the wildlife." },
}

-- Quest completed (rare remark), by mood
D.Quest = {
    cheerful = { "Quest done! Another happy villager!", "We're such heroes.", "Done! What's next on the list?" },
    easygoing = { "Another one done.", "That's the quest finished.", "Easy enough." },
    grumpy = { "Kill ten more boars. Riveting.", "Done. Hope the reward's worth it.", "Next time we pick a quest with less walking." },
}

-- Combat start barks, by courage (rare)
D.CombatStart = {
    brave = { "Charge!", "Is that all you've got?", "Come on, then!", "Leave this one to me!", "They don't stand a chance!" },
    steady = { "Here they come.", "Engaging.", "Stay sharp." },
    cautious = { "Careful, careful...", "Let's not overpull, okay?", "I'll stay back and keep an eye out.", "Watch our backs!", "Uh, that's a lot of them." },
}

-- Milestones (BotEvents.ON_MILESTONE)
D.Milestone = {
    rank = {
        [1] = { -- Seasoned
            cheerful = { "I think I'm finally getting the hang of this!", "I learned so much already! Thanks, {owner}!", "Did you see that? I'm getting good!" },
            easygoing = { "Starting to feel like I know what I'm doing out here.", "Getting the hang of it.", "Thanks for putting up with my rookie mistakes." },
            grumpy = { "Fine, I'm not completely useless anymore.", "Still learning. Don't say anything.", "I suppose I've improved. A little." },
        },
        [2] = { -- Veteran
            cheerful = { "We've been through so much! I'm a real veteran now!", "I can read a fight now. This is great!", "Look at me, {owner}! No rookie anymore!" },
            easygoing = { "We've been through a lot together. I'm no rookie anymore.", "Feels good to actually know what I'm doing.", "Veteran, huh? I'll take it." },
            grumpy = { "Veteran. Took long enough.", "Now I know exactly how bad your pulls are, {owner}.", "Experienced enough to know we're in trouble." },
        },
        [3] = { -- Elite
            cheerful = { "I'm on top of my game! Nothing gets past us!", "Honestly? We make an amazing team!", "Elite! Can you believe it?" },
            easygoing = { "Not many can keep up with us now.", "I'm on top of my game lately.", "This is getting easy." },
            grumpy = { "Elite. Now if only everyone else was.", "I'm good at this. You may compliment me now.", "Finally, the respect I deserve." },
        },
        [4] = { -- Gladiator
            cheerful = { "Gladiator! I never thought I'd get here when you first hired me!", "From rookie to gladiator - all thanks to you, {owner}!", "We did it! Nothing can stop us now!" },
            easygoing = { "Gladiator. Not bad for a nobody you hired off the street.", "There's nothing left that can surprise me. Let's show them.", "Gladiator. We earned this together." },
            grumpy = { "Gladiator. Obviously.", "Took a while, but I'm the best there is now. You're welcome.", "Gladiator. Now nobody gets to complain about my play." },
        },
    },
    bond = {
        [1] = { -- Companion
            cheerful = { "You know, I really like adventuring with you, {owner}.", "We're becoming quite the team!" },
            easygoing = { "Getting used to having you around, {owner}.", "This is starting to feel like a real partnership." },
            grumpy = { "You're... not the worst person to work for.", "I suppose you're growing on me. Slightly." },
        },
        [2] = { -- Friend
            cheerful = { "I'm glad you hired me, {owner}. Really glad.", "Friends? Friends! Definitely friends!" },
            easygoing = { "I'd call us friends by now, {owner}.", "Good to have someone to watch my back." },
            grumpy = { "Fine. We're friends. Don't make it weird.", "You're alright, {owner}. Don't tell anyone I said that." },
        },
        [3] = { -- Close Friend
            cheerful = { "I trust you with my life, {owner}. You know that, right?", "Best adventuring buddies ever!" },
            easygoing = { "Couldn't ask for a better partner.", "Wherever you go, I'm going too." },
            grumpy = { "If anyone touches you, they answer to me.", "I'd follow you into any dungeon. Even the ones with spiders." },
        },
        [4] = { -- Sworn Ally
            cheerful = { "Whatever happens, we face it together. Always!", "You're family now, {owner}." },
            easygoing = { "Sworn to your side, {owner}. For as long as it takes.", "{days} days, {bosses} bosses... and plenty more to come." },
            grumpy = { "I'd die for you. Probably have, a few times.", "No one else gets to hire me. Ever." },
        },
    },
    kills = {
        cheerful = { "That's {count} kills together! We're unstoppable!", "{count} down! Who's keeping score? Me!" },
        easygoing = { "{count} kills together. That's something.", "Huh. That makes {count} kills." },
        grumpy = { "{count} kills. And you still pull like a novice.", "That's {count}. My arms are tired." },
    },
    firstBoss = {
        cheerful = { "Our first boss together! I'll never forget {boss}!", "We did it! First boss down!" },
        easygoing = { "First boss together. {boss} won't be the last.", "One boss down. Many to go." },
        grumpy = { "First boss. Let's not make a habit of nearly dying.", "{boss}. That was closer than it should have been." },
    },
    bosses = {
        cheerful = { "{count} bosses together! We're legends!", "Boss number {count}! I'm keeping a list!" },
        easygoing = { "That's {count} bosses we've taken down together.", "{count} bosses. Not a bad record." },
        grumpy = { "{count} bosses and still no decent loot for me.", "Boss {count}. They're not getting any smarter." },
    },
    levels = {
        cheerful = { "{count} levels together! Remember when we were tiny?", "We've grown up so much! {count} levels!" },
        easygoing = { "{count} levels together now.", "We've come a long way. {count} levels." },
        grumpy = { "{count} levels of your terrible jokes.", "{count} levels. I've earned a raise." },
    },
    hours = {
        cheerful = { "{count} hours together already? Time flies!", "We've spent {count} hours adventuring! Best hours ever!" },
        easygoing = { "{count} hours on the road together.", "Been at this for {count} hours now." },
        grumpy = { "{count} hours. My feet hurt.", "{count} hours together. Do you ever sleep?" },
    },
    firstBgWin = {
        cheerful = { "Our first battleground win! Victory!", "We won! We actually won!" },
        easygoing = { "First win on the books.", "A win. Good start." },
        grumpy = { "One win. Don't get cocky.", "We won despite the team, not because of it." },
    },
    bgWins = {
        cheerful = { "{count} battleground wins! Glory!", "That's {count} wins! We're on a roll!" },
        easygoing = { "{count} battleground wins together.", "{count} wins. Getting good at this." },
        grumpy = { "{count} wins. Carrying gets tiring.", "{count}. I want my own honor bar." },
    },
    firstArenaWin = {
        cheerful = { "Our first arena win! Did you see that?!", "We won in the arena! Gladiators, here we come!" },
        easygoing = { "First arena win. Nicely played.", "One down in the arena." },
        grumpy = { "First arena win. Now let's not throw the next one.", "We won. Their healer was asleep." },
    },
    arenaWins = {
        cheerful = { "{count} arena wins! We're climbing!", "Arena win number {count}! We're unbeatable!" },
        easygoing = { "{count} arena wins together.", "{count}. We work well as a pair." },
        grumpy = { "{count} arena wins. Still waiting for my title.", "{count}. They keep walking into the same CC." },
    },
    quests = {
        cheerful = { "{count} quests done together! So many happy villagers!", "Quest number {count}! We're real heroes!" },
        easygoing = { "{count} quests together.", "That's {count} quests now." },
        grumpy = { "{count} quests. Most of them were about boars.", "{count} quests and nobody's thanked me once." },
    },
}

-- Idle talk, by mood
D.Idle = {
    cheerful = {
        "Isn't this great? Just us and the open road!",
        "I have a good feeling about today.",
        "What a lovely day for adventuring!",
        "We should get matching tabards sometime.",
        "I wonder what's over that hill. Treasure, maybe?",
        "You're doing great, {owner}. Just thought you should know.",
        "Every day with you is an adventure!",
        "I bet there's a dragon around here somewhere. Wouldn't that be exciting?",
        "Let's find something fun to do!",
        "Do you hear that? Sounds like adventure calling!",
    },
    easygoing = {
        "So where to next?",
        "Quiet out here.",
        "I could use a drink after this.",
        "Nice weather.",
        "No rush. We'll get there.",
        "Anything you need, just say the word.",
        "I've got my eye on the road. Lead on.",
        "Not bad, this whole adventuring thing.",
        "We should stop by a town soon. Repairs, food, the usual.",
        "Funny how fast you get used to the road.",
    },
    grumpy = {
        "Are we there yet?",
        "My boots are full of sand. Again.",
        "Remind me why I signed up for this.",
        "If we run into one more murloc, I'm going home.",
        "I'm not complaining. I'm just saying.",
        "Did you repair your gear? No? Of course not.",
        "Walking. More walking. Fantastic.",
        "Next time, we take the flight path.",
        "I swear that wolf has been following us.",
        "Whoever designed these roads should be fired.",
    },
}

-- Idle talk, by quirk
D.Quirk = {
    ["joker"] = {
        "Why did the gnome bring a ladder to the bar? He heard the drinks were on the house.",
        "I'd tell you a joke about Ironforge, but it's too deep.",
        "What do you call a dwarf on a mammoth? Short-sighted.",
        "I told a murloc a joke once. It said 'mrgllgl'. Tough crowd.",
        "Knock knock. Who's there? The Scourge. ...Okay, that one's not funny.",
        "Why don't undead ever lie? Because you can see right through them.",
        "I've got a great joke about mana. But you'd need a long time to get it.",
        "Why was the warlock so calm? Nothing ever got under his imp.",
    },
    ["foodie"] = {
        "I could really go for some spiced bread right now.",
        "Have you ever tried roasted boar ribs with a little honey? Life-changing.",
        "Stormwind's bakeries are good, but nothing beats a campfire stew.",
        "I'm saving my last mana biscuit. Don't even think about it.",
        "If we pass a cooking trainer, can we stop? Just for a minute?",
        "My grandmother made the best dragonbreath chili. It once melted a pot.",
        "Is it lunch yet? It feels like lunch.",
        "I packed sandwiches. Two of them are for emergencies. The others are also for emergencies.",
    },
    ["loremaster"] = {
        "Did you know this land was shaped by the Titans? Fascinating stuff.",
        "Some say the Burning Legion has tried to invade this world many times.",
        "I've been reading about the old dragon aspects. Each guards a piece of the world.",
        "There's history everywhere here, if you know where to look.",
        "The Night Elves were here long before any of us. Ten thousand years, they say.",
        "Every ruin we pass has a story. Most of them end badly.",
        "I keep a journal of everywhere we go. For the archives.",
        "Scholars still argue about where the trolls first built their empires.",
    },
    ["competitor"] = {
        "I'm counting kills, by the way. I'm ahead.",
        "Race you to the next one?",
        "Bet I can take the next pack faster than you.",
        "Second place is just the first loser, {owner}.",
        "I'll top the damage meters today. Mark my words.",
        "One day I'll have a gladiator title. You'll see.",
        "Did you see that crit? Write that down.",
        "Losing is not an option. Ever.",
    },
    ["superstitious"] = {
        "Don't step on that crack. Bad luck.",
        "I always enter dungeons left foot first. Never died that way. Well, rarely.",
        "A black cat just crossed our path. We should turn back.",
        "Never say 'this will be easy'. It never is after that.",
        "I knocked on wood three times. We should be fine now.",
        "My lucky charm says today's a good day. Mostly.",
        "Don't open that chest. It looks cursed. ...Fine, open it.",
        "Thirteen enemies in that camp. That's an omen.",
    },
    ["explorer"] = {
        "Look at that view! We should come back here sometime.",
        "I wonder what's on the other side of those mountains.",
        "I've always wanted to see the top of every peak in Azeroth.",
        "Let's take the scenic route. Just once?",
        "Every corner of this world has something new. I love it.",
        "I'm drawing a map as we go. It's... mostly accurate.",
        "There's a cave over there I've never seen before. Tempting.",
        "Someday I'm going to see Northrend's farthest glacier.",
    },
    ["penny-pincher"] = {
        "Do you know how much repairs cost these days? Highway robbery.",
        "Don't sell that! It's worth at least three silver more at the auction house.",
        "Every copper counts, {owner}.",
        "I've been saving up. Almost have enough for... well, saving more.",
        "Free food at the inn? Count me in.",
        "We could vendor all this junk, you know. It adds up.",
        "That merchant overcharged us. I'm sure of it.",
        "I found two copper on the ground earlier. Today's a good day.",
    },
    ["gear-lover"] = {
        "Is that a new weapon? Let me see. Ooh, nice enchant.",
        "I'd trade my left boot for a better helmet.",
        "One more upgrade and I'll finally match.",
        "You should get that armor reforged. Er, re-enchanted.",
        "Do these shoulders make me look heroic? Be honest.",
        "I polish my gear every night. You can tell, right?",
        "If that boss drops a shiny staff, it's mine. Just saying.",
        "The right gear is half the fight. The other half is also gear.",
    },
    ["night owl"] = {
        "Is it late? I'm just getting started.",
        "The world is so peaceful at night.",
        "Mornings are overrated.",
        "I do my best work after the sun goes down.",
        "Coffee? No? Strong tea, then.",
        "Stars are out. Perfect adventuring weather.",
        "Some people sleep. I prefer to keep watch.",
        "Did you know the night sky changes depending on where you stand in Azeroth?",
    },
    ["poet"] = {
        "Through forest and field we wander, the road forever yonder.",
        "Steel and spell and shadowed hall - we stand together, through it all.",
        "The wind speaks of battles past. Our tale, I think, is meant to last.",
        "Some write of kings. I'd rather write of us.",
        "A sword, a friend, a winding way - what better start to any day?",
        "I'm composing a ballad about our adventures. It's... still a work in progress.",
        "Every scar's a verse, every victory a chorus.",
        "When the bards sing of {owner}, I hope they mention me.",
    },
}

-- Memories: idle lines about your history together (need a bond history)
D.Memory = {
    "Remember {firstboss}? Our very first boss together.",
    "{bosses} bosses together. Who's counting? I am.",
    "We've been on the road for {hours} hours now. Feels like yesterday you hired me.",
    "{kills} kills together. That's a lot of loot to sort through.",
    "Still thinking about {lastboss}. Good fight.",
    "{days} days since you hired me. Best decision you ever made.",
    "{quests} quests together. The villagers should build us a statue.",
    "Remember when I was a rookie? Now look at us - {rank}.",
    "You know, I've died {deaths} times on your watch. Just saying.",
    "We've come a long way, {owner}. {bond} - that means something to me.",
    "I keep a tally. {kills} kills, {bosses} bosses, {quests} quests. Not bad.",
    "Next time we see something like {lastboss}, I want the first hit.",
}
