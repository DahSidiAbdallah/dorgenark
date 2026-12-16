// Who says what, when (included by travel_talk.h): the story's chapter and the steps it goes
// for (first, last; the keys of the game's loading recaps, rc\param\purpose\loading_2;
// chapter 8 has no steps, -1), where it can be said, the character, the words. Three lines
// of at most 30 letters (longer ones reach the corner map's place). A line that says "Jaster"
// or "kid" is only for Jaster. Chapter 0: any time; every character has one that names
// nobody and can be said aboard (Where::Anywhere). Away lines say to go back to the ship, so
// they are never said on it; for each character they come before the Anywhere ones, so away
// from the ship the one that says where to go is chosen. tests/test_travel_talk.cpp checks
// all of this.
//
// Each step's lines follow the game's recap for that step (story-texts.txt from `python
// setup.py story-texts`): what has happened by then and where the party heads next. Its
// lines run to the step before the next recap's. A step can be set after its recap's events
// have played (Dah, 2026-12-13: still chapter 11 step 10 while gathering the Drigellum, which
// is step 12,10's recap), never before them, so a line says nothing that only a LATER recap
// tells (NO SPOILERS, Dah, 2026-12-12). The helm is named only where kStoryPlaces says the
// story's goal is the ship or another planet; where it can't tell, kNotYet's words say to
// wait and point nowhere. Nobody speaks where they are away from the party (Zegram from 9,20,
// Jupis and Deego before they join).

// The helm first: the story moved and the helm hasn't been visited since, so whatever waits
// on the way there (a scene on the deck, a talk at the helm) plays before the ship flies. Its
// chapter lines are for the steps whose goal is the ship or another planet (Goal::Aboard).
constexpr Line kSeeHelm[] = {
    // 2,10: the first flight.
    {2, 0, 19, Where::Anywhere, "Simon", "Yer first voyage! Let's see\nthe helm before we go\nanywhere."},
    {2, 0, 19, Where::Anywhere, "Steve", "Our voyage has only begun.\nShall we see the helm before\nanything else?"},
    {2, 0, 19, Where::Anywhere, "Kisala", "We've only just set out!\nLet's look in at the helm\nfirst."},
    // 4,10: the ship is fixed; to Zerard and the Galaxy Corporation for the visa.
    {4, 10, 19, Where::Away, "Kisala", "We need that visa, Jaster!\nBack to the ship, and let's\nset course for Zerard."},
    {4, 10, 19, Where::Away, "Kisala", "We need that visa! Back to\nthe ship, and let's set\ncourse for Zerard."},
    {4, 10, 19, Where::Anywhere, "Kisala", "Zerard's where we get our\nvisa. Let's see the helm\nand get going!"},
    {4, 10, 19, Where::Away, "Zegram", "No visa, no flying far, kid.\nBack to the ship. Zerard\nwon't come to us."},
    {4, 10, 19, Where::Away, "Zegram", "No visa, no flying far. Back\nto the ship. Zerard won't\ncome to us."},
    {4, 10, 19, Where::Anywhere, "Zegram", "Zerard, then. Get us a visa\nbefore someone asks for one.\nHelm first."},
    {4, 10, 19, Where::Anywhere, "Steve", "If I may, the visa awaits us\non Zerard. Shall we see the\nhelm first?"},
    {4, 10, 19, Where::Away, "Simon", "Visa's on Zerard, so back to\nthe ship we go! Helm first!"},
    // 5,30: the factory is theirs; the voyage goes on.
    {5, 30, 99, Where::Anywhere, "Kisala", "A whole factory of our own!\nLet's tell everyone at the\nhelm before we fly."},
    {5, 30, 99, Where::Anywhere, "Simon", "Our own factory! Let's crow\nabout it at the helm before\nwe set sail!"},
    {5, 30, 99, Where::Away, "Steve", "A splendid result! If I may,\nback to the ship now. The\nhelm will want a report."},
    {5, 30, 99, Where::Anywhere, "Zegram", "Good haul. Now the helm, and\nwe get back on the road."},
    // 6,10: the captain asleep, peace aboard.
    {6, 10, 19, Where::Anywhere, "Kisala", "It's so quiet aboard lately.\nLet's look in at the helm\nbefore we go."},
    {6, 10, 19, Where::Anywhere, "Jupis", "Hmph. This ship needs my\neye. The helm first, then\nyour little errands."},
    {6, 10, 19, Where::Away, "Zegram", "Quiet days never last, kid.\nBack to the ship, and check\nthe helm."},
    {6, 10, 19, Where::Away, "Zegram", "Quiet days never last. Back\nto the ship, and check the\nhelm."},
    {6, 10, 19, Where::Anywhere, "Steve", "Peace and quiet at last.\nStill, I'd feel better after\na look at the helm."},
    // 6,20: the captain is awake and calls Jaster to the bridge.
    {6, 20, 29, Where::Anywhere, "Kisala", "Papa's awake, Jaster! He's\nasking for you at the helm.\nLet's go!"},
    {6, 20, 29, Where::Anywhere, "Kisala", "Papa's finally awake! He'll be\nwaiting at the helm. Let's go\nand see him first."},
    {6, 20, 29, Where::Anywhere, "Steve", "The captain is awake at last!\nIt would be most improper not\nto see the helm first."},
    {6, 20, 29, Where::Anywhere, "Simon", "The cap'n's up and about! Best\nshow our faces at the helm\nbefore we go anywhere."},
    {6, 20, 29, Where::Anywhere, "Jupis", "So the old man finally woke.\nHe'll want us at the helm, I\nexpect. Hmph."},
    {6, 20, 29, Where::Away, "Zegram", "The old man's awake and wants\nyou, kid. Back to the ship."},
    {6, 20, 29, Where::Away, "Zegram", "The old man's awake. Back to\nthe ship, before he gets\nimpatient."},
    // 6,30: Eden's treasure; the Great Tablet at Vedan's mine.
    {6, 30, 39, Where::Anywhere, "Kisala", "Papa's counting on us to find\nthe Great Tablet! Let's set\ncourse for Vedan."},
    {6, 30, 39, Where::Anywhere, "Jupis", "Eden's treasure and a tablet\nto find it? Intriguing. The\nhelm, then."},
    {6, 30, 39, Where::Away, "Simon", "Treasure, cap'n's orders! Back\nto the ship and off to Vedan!"},
    {6, 30, 39, Where::Anywhere, "Steve", "Vedan's mine awaits us, I\nbelieve. Shall we stop at the\nhelm on our way?"},
    {6, 30, 39, Where::Away, "Zegram", "Vedan, then. Back to the ship,\nkid, and let's get moving."},
    {6, 30, 39, Where::Anywhere, "Zegram", "Vedan, then. See the helm, and\nlet's get moving."},
    // 6,50: the tablet flown off, Angela's bar burned.
    {6, 50, 99, Where::Anywhere, "Kisala", "I'm worried about Angela...\nLet's talk it over at the\nhelm before we go."},
    {6, 50, 99, Where::Anywhere, "Jupis", "The tablet is gone, and you\nwant to fly off blind? The\nhelm first. Hmph."},
    {6, 50, 99, Where::Anywhere, "Deego", "They burned Angela's place\nand took the tablet. Let's\nsee the helm, partner."},
    {6, 50, 99, Where::Away, "Lilika", "Those who took the tablet\nwill not wait. Let us return\nto the ship."},
    // 8: the Key Pieces, on three planets.
    {8, -1, 99, Where::Anywhere, "Kisala", "The Key Pieces are what we're\nafter. Let's stop at the helm\nbefore we fly."},
    {8, -1, 99, Where::Anywhere, "Zegram", "Three pieces, three worlds.\nSee the helm before we go."},
    {8, -1, 99, Where::Anywhere, "Lilika", "The Key Pieces lie far apart.\nLet us visit the helm before\nwe go on."},
    // 9,10: all three Key Pieces; to the captain.
    {9, 10, 19, Where::Anywhere, "Kisala", "We have all three Key Pieces!\nLet's show Papa at the helm."},
    {9, 10, 19, Where::Anywhere, "Zegram", "All three pieces. Good. Let's\ntake them to the helm."},
    {9, 10, 19, Where::Away, "Steve", "All three Key Pieces at last!\nIf I may, back to the ship to\nconsult the captain."},
    {9, 10, 19, Where::Anywhere, "Deego", "Three for three, partner.\nLet's see what the captain\nmakes of 'em at the helm."},
    {9, 10, 19, Where::Away, "Lilika", "The pieces are ours. Let us\nreturn to the ship and seek\nthe captain's counsel."},
    // 9,20: the Key Pieces taken; to the ruins in Rosa's desert.
    {9, 20, 29, Where::Anywhere, "Kisala", "We have to get those Key\nPieces back! To the helm,\nquick, and on to Rosa!"},
    {9, 20, 29, Where::Away, "Simon", "Back to the ship! We're not\nletting him get to those\nruins first!"},
    {9, 20, 29, Where::Anywhere, "Jupis", "Betrayed by your own crew.\nPredictable. The helm, now.\nRosa awaits."},
    {9, 20, 29, Where::Anywhere, "Lilika", "Trust broken is hard to\nmend. Let us reach the helm\nand make haste to Rosa."},
    {9, 20, 29, Where::Away, "Deego", "No time to lose, partner.\nBack to the ship, and let's\nhead for Rosa."},
    // 10,30: on to Eden.
    {10, 30, 99, Where::Anywhere, "Kisala", "Eden's waiting, Jaster. Let's\nsee the helm, and go\ntogether."},
    {10, 30, 99, Where::Anywhere, "Kisala", "Eden is waiting for us. Let's\nsee the helm, and go\ntogether."},
    {10, 30, 99, Where::Anywhere, "Jupis", "Eden at last. I've waited\nlong enough. The helm, now."},
    {10, 30, 99, Where::Away, "Deego", "Next stop, Eden. Back to the\nship, partner."},
    {10, 30, 99, Where::Anywhere, "Steve", "Eden, at long last! I confess\nI'm rather nervous. The helm\nfirst, I think."},
    {10, 30, 99, Where::Anywhere, "Lilika", "Eden lies ahead. Let us go to\nthe helm with steady hearts."},
    {10, 30, 99, Where::Away, "Simon", "Eden, here we come! Back to\nthe ship, everyone!"},
    // Any time: away from the ship first, then the ones said aboard too.
    {0, 0, 99, Where::Away, "Kisala", "Wait, Jaster! Let's go back to\nthe Dorgenark first. We should\ncheck in at the helm."},
    {0, 0, 99, Where::Away, "Kisala", "Wait! Let's go back to the\nDorgenark first and check in\nat the helm."},
    {0, 0, 99, Where::Anywhere, "Kisala", "Wait, Jaster! Let's check in\nat the helm before we fly\noff. Just to be sure."},
    {0, 0, 99, Where::Anywhere, "Kisala", "Wait! Let's check in at the\nhelm before we fly off. Just\nto be sure."},
    {0, 0, 99, Where::Away, "Zegram", "Not so fast, kid. Back to the\nDorgenark, and see to the\nhelm first."},
    {0, 0, 99, Where::Away, "Zegram", "Not so fast. Back to the\nDorgenark, and see to the\nhelm first."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Not so fast, kid. The helm\nfirst. Then we fly."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Not so fast. The helm first.\nThen we fly."},
    {0, 0, 99, Where::Away, "Jaster", "Hang on. I want to head back\nto the Dorgenark and check\nthe helm first."},
    {0, 0, 99, Where::Anywhere, "Jaster", "Hang on. I want to check in\nat the helm before we go."},
    {0, 0, 99, Where::Away, "Lilika", "Wait. It is wiser to return\nto the Dorgenark and visit\nthe helm first."},
    {0, 0, 99, Where::Anywhere, "Lilika", "Wait. It is wiser to stop\nby the helm before we leave."},
    {0, 0, 99, Where::Away, "Simon", "Whoa there! Back to the\nDorgenark first. They'll be\nwaiting at the helm!"},
    {0, 0, 99, Where::Anywhere, "Simon", "Whoa there! Helm first, then\nwe can fly off!"},
    {0, 0, 99, Where::Away, "Steve", "If I may, we really ought to\nstop by the Dorgenark's helm\nbefore we depart."},
    {0, 0, 99, Where::Anywhere, "Steve", "If I may, we really ought to\nstop by the helm before we\ndepart."},
    {0, 0, 99, Where::Away, "Jupis", "Leaving without checking the\nhelm? Illogical. Back to the\nDorgenark first."},
    {0, 0, 99, Where::Anywhere, "Jupis", "Flying off without a word to\nthe helm? Illogical."},
    {0, 0, 99, Where::Away, "Deego", "Easy, partner. Let's drop by\nthe Dorgenark's helm before\nwe head off."},
    {0, 0, 99, Where::Anywhere, "Deego", "Easy, partner. Let's drop by\nthe helm before we head off."},
    {0, 0, 99, Where::Anywhere, "", "Let's stop by the helm first."},
};

// The story moved, but its recap doesn't tell where the party goes next (a robot's missing
// part): Travel still waits for the helm,
// but nobody says to go there (Goal::Unknown). No ship, no helm, no bridge in these words.
constexpr Line kNotYet[] = {
    // 9,40: a robot in the labyrinth that knows Kisala.
    {9, 40, 49, Where::Anywhere, "Kisala", "That robot knew my name...\nLet's not leave until we\nknow why."},
    {9, 40, 49, Where::Anywhere, "Steve", "A robot who knows Miss\nKisala? I must know more\nbefore we go."},
    // Any time
    {0, 0, 99, Where::Anywhere, "Kisala", "Wait, Jaster! Let's not\nteleport just yet. I don't\nthink we're done."},
    {0, 0, 99, Where::Anywhere, "Kisala", "Wait! Let's not teleport just\nyet. I don't think we're\ndone."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Hold it, kid. Something's\nstill moving. Don't jump yet."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Hold it. Something's still\nmoving. Don't jump yet."},
    {0, 0, 99, Where::Anywhere, "Jaster", "Hang on. I've got a feeling\nwe shouldn't jump just yet."},
    {0, 0, 99, Where::Anywhere, "Lilika", "Patience. The way forward is\nnot yet clear to me."},
    {0, 0, 99, Where::Anywhere, "Simon", "Whoa, hold it! Something's\nup. No jumping just yet!"},
    {0, 0, 99, Where::Anywhere, "Steve", "I'm afraid I must recommend\nwe not teleport just yet."},
    {0, 0, 99, Where::Anywhere, "Jupis", "Teleport now? With things\nstill in motion? Illogical."},
    {0, 0, 99, Where::Anywhere, "Deego", "Easy, partner. Let's not jump\nanywhere just yet."},
    {0, 0, 99, Where::Anywhere, "", "Let's not teleport just yet."},
};

// The story's goal is on one planet and the party on another (Goal::Elsewhere, Dah,
// 2026-12-13: on Vedan with the Drigellum on Mariglenn): only the helm gets there. Its
// chapter lines are for steps whose goal is on a planet (Goal::Here), and name it.
constexpr Line kElsewhere[] = {
    // 4,30 and 5,10-20: the Galaxy Corporation, then the factory, on Zerard.
    {4, 30, 99, Where::Anywhere, "Kisala", "The Galaxy Corporation is on\nZerard. Let's set course\nthere from the helm."},
    {4, 30, 99, Where::Anywhere, "Steve", "If I may, the Galaxy\nCorporation is on Zerard.\nThe helm will take us."},
    {5, 10, 19, Where::Anywhere, "Kisala", "The Galaxy Corporation is on\nZerard. Let's set course\nthere from the helm."},
    {5, 10, 19, Where::Anywhere, "Steve", "If I may, the Galaxy\nCorporation is on Zerard.\nThe helm will take us."},
    {5, 20, 29, Where::Anywhere, "Kisala", "That factory is on Zerard.\nLet's set course there from\nthe helm."},
    {5, 20, 29, Where::Anywhere, "Simon", "The factory's on Zerard! To\nthe helm, and off we go!"},
    // 6,40: Gale in the mining town, on Vedan.
    {6, 40, 49, Where::Anywhere, "Kisala", "We should see Gale on Vedan.\nLet's set course from the\nhelm."},
    {6, 40, 49, Where::Anywhere, "Jupis", "That miner, Gale, is on Vedan.\nNot here. The helm. Hmph."},
    // 7,10: the tablet in Rosa's desert ruins.
    {7, 10, 99, Where::Anywhere, "Kisala", "The Great Tablet is on Rosa.\nLet's set course there from\nthe helm."},
    {7, 10, 99, Where::Away, "Zegram", "Wrong planet, kid. Back to\nthe ship. Rosa's desert waits."},
    {7, 10, 99, Where::Away, "Zegram", "Wrong planet. Back to the\nship. Rosa's desert waits."},
    {7, 10, 99, Where::Anywhere, "Jupis", "The ruins are on Rosa, not\nhere. The helm, then. Hmph."},
    // 8: no Key Piece left on this planet.
    {8, -1, 99, Where::Anywhere, "Kisala", "There's no Key Piece for us\nhere. Let's pick another\nplanet at the helm."},
    {8, -1, 99, Where::Anywhere, "Zegram", "No Key Piece here. The helm,\nand on to the next ruins."},
    {8, -1, 99, Where::Anywhere, "Lilika", "This world holds no Key Piece\nfor us now. Let the helm show\nus the next."},
    // 9,30: the puzzle and the labyrinth on Rosa.
    {9, 30, 39, Where::Anywhere, "Kisala", "The way to Eden is sealed on\nRosa. Let's head there from\nthe helm."},
    {9, 30, 39, Where::Anywhere, "Jupis", "The puzzle is on Rosa, not\nhere. The helm. Now."},
    // 9,50 and 10,10: the Kuje Desert, on Rosa.
    {9, 50, 99, Where::Anywhere, "Kisala", "The Kuje Desert is on Rosa.\nLet's set course there from\nthe helm."},
    {9, 50, 99, Where::Anywhere, "Deego", "The Kuje Desert's on Rosa,\npartner. Helm first, then\nthe sand."},
    {10, 10, 19, Where::Anywhere, "Kisala", "The Kuje Desert is on Rosa.\nLet's set course there from\nthe helm."},
    {10, 10, 19, Where::Anywhere, "Deego", "The Kuje Desert's on Rosa,\npartner. Helm first, then\nthe sand."},
    // 10,20: the village in the Kuje Desert, on Rosa.
    {10, 20, 29, Where::Anywhere, "Kisala", "That village is out in the\nKuje Desert. Let's fly to\nRosa from the helm."},
    {10, 20, 29, Where::Anywhere, "Deego", "The Kuje village is on Rosa,\npartner. Helm first."},
    // 11,10: Mother, on Mariglenn.
    {11, 10, 99, Where::Away, "Kisala", "Mariglenn still needs us,\nJaster. Back to the ship!"},
    {11, 10, 99, Where::Away, "Kisala", "Mariglenn still needs us!\nBack to the ship, and home."},
    {11, 10, 99, Where::Anywhere, "Kisala", "Mariglenn still needs us.\nLet's set course from the\nhelm."},
    {11, 10, 99, Where::Anywhere, "Lilika", "Mother waits on Mariglenn.\nTo the helm, and onward."},
    {11, 10, 99, Where::Away, "Deego", "Mother's not on this rock,\npartner. Back to the ship."},
    {11, 10, 99, Where::Anywhere, "Deego", "Mother's not on this rock,\npartner. Let's see the helm."},
    // 12,10: the Drigellum, in Gulza Sanctuary on Mariglenn.
    {12, 10, 99, Where::Away, "Deego", "Those Drigellum are on\nMariglenn, partner. Back to\nthe ship."},
    {12, 10, 99, Where::Anywhere, "Deego", "The Drigellum are waiting on\nMariglenn, partner. Helm\nfirst."},
    {12, 10, 99, Where::Anywhere, "Kisala", "The Drigellum are in Gulza\nSanctuary. Let's head there\nfrom the helm."},
    {12, 10, 99, Where::Anywhere, "Lilika", "Our hearts' trial waits in\nGulza Sanctuary. To the helm."},
    {12, 10, 99, Where::Anywhere, "Jupis", "Drigellum don't grow on this\nplanet. Hmph. The helm."},
    {12, 10, 99, Where::Away, "Zegram", "Wrong planet for Drigellum,\nkid. Back to the ship."},
    {12, 10, 99, Where::Away, "Zegram", "Wrong planet for Drigellum.\nBack to the ship."},
    {12, 10, 99, Where::Away, "Simon", "The Drigellum's on Mariglenn!\nBack to the ship, everyone!"},
    {12, 10, 99, Where::Anywhere, "Steve", "If I may, the Drigellum are\non Mariglenn. The helm, then?"},
    // 13,10: Yuvan at the sanctuary's entrance.
    {13, 10, 19, Where::Anywhere, "Kisala", "Yuvan's waiting at Gulza\nSanctuary. Let's go from the\nhelm!"},
    {13, 10, 19, Where::Anywhere, "Zegram", "Yuvan's not here. The helm,\nand on to Mariglenn."},
    // 13,20: Mother's lair, on Mariglenn.
    {13, 20, 99, Where::Anywhere, "Kisala", "Mother's lair is on Mariglenn.\nLet's set course from the\nhelm, all together."},
    {13, 20, 99, Where::Anywhere, "Deego", "The last fight's on Mariglenn,\npartner. The helm, when\nyou're ready."},
    // Any time: away from the ship first, then the ones said aboard too.
    {0, 0, 99, Where::Away, "Kisala", "Jaster, what we need isn't on\nthis planet. Back to the ship!"},
    {0, 0, 99, Where::Away, "Kisala", "What we need isn't on this\nplanet! Back to the ship."},
    {0, 0, 99, Where::Anywhere, "Kisala", "Jaster, what we need is on\nanother planet. To the helm!"},
    {0, 0, 99, Where::Anywhere, "Kisala", "What we need is on another\nplanet. Let's go to the helm!"},
    {0, 0, 99, Where::Away, "Zegram", "Wrong planet, kid. Back to\nthe ship."},
    {0, 0, 99, Where::Away, "Zegram", "Wrong planet. Back to the\nship."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Wrong planet, kid. The helm\nwill get us where we need."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Wrong planet. The helm will\nget us where we need."},
    {0, 0, 99, Where::Away, "Jaster", "This isn't where we need to\nbe. Back to the ship."},
    {0, 0, 99, Where::Anywhere, "Jaster", "This isn't where we need to\nbe. Let's see the helm."},
    {0, 0, 99, Where::Away, "Lilika", "Our path lies on another\nworld. Let us return to the\nship."},
    {0, 0, 99, Where::Anywhere, "Lilika", "Our path lies on another\nworld. To the helm."},
    {0, 0, 99, Where::Away, "Simon", "Wrong planet, folks! Back to\nthe ship!"},
    {0, 0, 99, Where::Anywhere, "Simon", "Wrong planet, folks! Up to\nthe helm!"},
    {0, 0, 99, Where::Away, "Steve", "If I may, our business is on\nanother planet. Back to the\nship?"},
    {0, 0, 99, Where::Anywhere, "Steve", "If I may, our business is on\nanother planet. The helm?"},
    {0, 0, 99, Where::Away, "Jupis", "Searching the wrong planet?\nIllogical. Back to the ship."},
    {0, 0, 99, Where::Anywhere, "Jupis", "Searching the wrong planet?\nIllogical. The helm."},
    {0, 0, 99, Where::Away, "Deego", "Wrong rock, partner. Back to\nthe ship."},
    {0, 0, 99, Where::Anywhere, "Deego", "Wrong rock, partner. Let's\nsee the helm."},
    {0, 0, 99, Where::Anywhere, "", "What we need is elsewhere.\nLet's go to the helm."},
};

// Stay for now: the story wants the party here. The game's transporters may not teleport,
// or the helm was asked since the story moved and its own story kept the galaxy map closed,
// or the story moved at a step whose goal is on this planet (Goal::Here in kStoryPlaces,
// travel_talk.h). Its chapter lines are for those steps.
constexpr Line kStayHere[] = {
    // 1,10-40: the beast in Salgin; the ship out in the dunes.
    {1, 0, 99, Where::Anywhere, "Simon", "Hold your horses! We've still\ngot business here on Rosa."},
    {1, 0, 99, Where::Anywhere, "Steve", "If I may, our business here\non Rosa is not yet finished."},
    // 2,20: an emergency landing on Juraika; no booster oil without Fire Fruit.
    {2, 20, 29, Where::Anywhere, "Simon", "The ship's in no shape to fly!\nNo booster oil till we find\nsome Fire Fruit."},
    {2, 20, 29, Where::Anywhere, "Steve", "I regret to say the ship can't\nfly. We need Fire Fruit for\nthe booster oil."},
    {2, 20, 29, Where::Anywhere, "Zegram", "Ship's going nowhere, kid.\nFind that Fire Fruit first."},
    {2, 20, 29, Where::Anywhere, "Zegram", "Ship's going nowhere. Let's\nfind that Fire Fruit first."},
    {2, 20, 29, Where::Anywhere, "Kisala", "The ship can't fly like this!\nWe have to find that Fire\nFruit first."},
    // 2,30: no Fire Fruit; the Burkaqua may know.
    {2, 30, 39, Where::Anywhere, "Kisala", "No Fire Fruit anywhere... The\nBurkaqua might know where to\nlook!"},
    {2, 30, 39, Where::Anywhere, "Steve", "Perhaps the Burkaqua know of\nthe Fire Fruit. I suggest we\nask them."},
    {2, 30, 39, Where::Anywhere, "Simon", "Still no fruit! Let's find\nthese Burkaqua folk and ask!"},
    {2, 30, 39, Where::Anywhere, "Zegram", "No fruit, no oil, no flying.\nTime to find the Burkaqua."},
    // 2,40: Miri saved; to Burkaqua Village.
    {2, 40, 99, Where::Anywhere, "Kisala", "Miri's sister needs our help.\nLet's head to Burkaqua\nVillage!"},
    {2, 40, 99, Where::Anywhere, "Zegram", "We said we'd help. The\nvillage is this way, kid."},
    {2, 40, 99, Where::Anywhere, "Zegram", "We said we'd help. The\nvillage is this way."},
    {2, 40, 99, Where::Anywhere, "Steve", "We did promise to visit the\nvillage. It would be rude to\nleave now."},
    {2, 40, 99, Where::Anywhere, "Simon", "The ship can't fly anyhow!\nMight as well see this\nvillage."},
    // 3,10: the village sick from the Dark Fruit.
    {3, 10, 19, Where::Anywhere, "Kisala", "We can't leave, not with the\nwhole village so ill. Let's\nask around some more."},
    {3, 10, 19, Where::Anywhere, "Steve", "The villagers are gravely ill.\nI suggest we learn more about\nthis Dark Fruit."},
    {3, 10, 19, Where::Anywhere, "Zegram", "Sick village, broken ship.\nAsk around. Somebody knows\nsomething."},
    {3, 10, 19, Where::Anywhere, "Simon", "Dark Fruit? Sounds nasty!\nLet's find out more before\nanything else."},
    // 3,20: Miri in the Maiden's Shrine.
    {3, 20, 29, Where::Anywhere, "Kisala", "Leave? Now? Jaster, Miri needs\nus! We have to reach her in\ntime!"},
    {3, 20, 29, Where::Anywhere, "Kisala", "Leave? Now? Miri needs us! We\nhave to reach the Shrine in\ntime!"},
    {3, 20, 29, Where::Anywhere, "Lilika", "My sister's life hangs on us.\nI will not leave this place."},
    {3, 20, 29, Where::Anywhere, "Zegram", "Can't fly yet anyway. The\nShrine first, and make it\nquick."},
    {3, 20, 29, Where::Anywhere, "Steve", "Miss Miri is in danger! The\nShrine, if you please, and\nquickly!"},
    // 3,30: where is the Star God's altar?
    {3, 30, 39, Where::Anywhere, "Kisala", "Where could that altar be?\nLet's keep asking around."},
    {3, 30, 39, Where::Anywhere, "Lilika", "The Star God's altar is near.\nWe search until we find it."},
    {3, 30, 39, Where::Anywhere, "Zegram", "An altar nobody can find.\nKeep looking."},
    {3, 30, 39, Where::Anywhere, "Simon", "An altar? Somewhere in this\njungle? Let's keep at it!"},
    // 3,40: the Freeze Shot fixed; the way to the altar.
    {3, 40, 49, Where::Anywhere, "Kisala", "The Freeze Shot works now! The\naltar's this way, I'm sure."},
    {3, 40, 49, Where::Anywhere, "Steve", "With the Freeze Shot mended,\nthe way to the altar is open."},
    {3, 40, 49, Where::Anywhere, "Zegram", "Path's open. The altar's out\nthere. Let's move."},
    {3, 40, 49, Where::Anywhere, "Lilika", "The path is open. We go on to\nthe altar."},
    // 3,50: up the waterfall, Zegram gone; on to the altar.
    {3, 50, 99, Where::Anywhere, "Kisala", "Zegram's gone, but we can't\nstop now. The altar's close!"},
    {3, 50, 99, Where::Anywhere, "Lilika", "We have come too far to turn\nback. The altar awaits."},
    {3, 50, 99, Where::Anywhere, "Steve", "Onward to the altar. I do\nhope Mr. Zegram is all right."},
    {3, 50, 99, Where::Anywhere, "Simon", "Can't turn back after that\nclimb! Altar's up ahead!"},
    // 4,20: mistaken for bombers, in Rosencaster Prison.
    {4, 20, 29, Where::Anywhere, "Kisala", "We're locked up for something\nwe didn't do! We have to get\nout of here."},
    {4, 20, 29, Where::Anywhere, "Zegram", "Bombers? Us? First we get out\nof this prison. Then we talk."},
    {4, 20, 29, Where::Anywhere, "Simon", "Prison walls won't hold us!\nLet's find a way out!"},
    {4, 20, 29, Where::Anywhere, "Steve", "I'm afraid we are prisoners.\nEscape seems the wisest plan."},
    {4, 20, 29, Where::Anywhere, "Lilika", "These walls will not hold us.\nWe escape, together."},
    // 4,30: out, with an inmate; to the Galaxy Corporation.
    {4, 30, 99, Where::Anywhere, "Kisala", "We're out! Now let's get to\nthe Galaxy Corporation and\nfinish this."},
    {4, 30, 99, Where::Anywhere, "Zegram", "We're out. The Galaxy\nCorporation is next. Keep\nyour head down, kid."},
    {4, 30, 99, Where::Anywhere, "Zegram", "We're out. The Galaxy\nCorporation is next. Keep\nyour heads down."},
    {4, 30, 99, Where::Anywhere, "Steve", "Free at last! The Galaxy\nCorporation is our next\nstop, I believe."},
    {4, 30, 99, Where::Anywhere, "Simon", "Out at last! Now let's settle\nthis visa business for good!"},
    // 5,10: still on the way to the Galaxy Corporation.
    {5, 10, 19, Where::Anywhere, "Kisala", "We still don't have our visa.\nWe can't go anywhere without\nit!"},
    {5, 10, 19, Where::Anywhere, "Zegram", "The Galaxy Corporation first.\nWe're not done here."},
    {5, 10, 19, Where::Anywhere, "Steve", "We have yet to reach the\nGalaxy Corporation. Shall\nwe press on?"},
    {5, 10, 19, Where::Anywhere, "Lilika", "Our errand here is not done.\nThe Galaxy Corporation first."},
    // 5,20: someone holds the factory; sneak in.
    {5, 20, 29, Where::Anywhere, "Kisala", "Someone's taken over the\nfactory! We have to sneak in\nand stop him."},
    {5, 20, 29, Where::Anywhere, "Simon", "A hijacked factory? Let's\nsneak in and teach him a\nlesson!"},
    {5, 20, 29, Where::Anywhere, "Zegram", "Quiet now. We get into that\nfactory, and we find him."},
    {5, 20, 29, Where::Anywhere, "Steve", "A stealthy approach to the\nfactory seems best, I think."},
    // 6,40: Gale in the mining town.
    {6, 40, 49, Where::Anywhere, "Kisala", "We came for the Great Tablet!\nPapa's counting on us."},
    {6, 40, 49, Where::Anywhere, "Jupis", "Some brute named Gale in our\nway? How tiresome. Deal with\nhim."},
    {6, 40, 49, Where::Anywhere, "Zegram", "Gale's trouble, kid. We sort\nhim out before we go anywhere."},
    {6, 40, 49, Where::Anywhere, "Zegram", "Gale's trouble. We sort him\nout before we go anywhere."},
    {6, 40, 49, Where::Anywhere, "Simon", "We're not leaving this town\nwithout that tablet!"},
    // 7,10: across the Sylvazard Desert on foot to the ruins.
    {7, 10, 99, Where::Anywhere, "Kisala", "Somebody has the Great Tablet.\nWe can't turn back now!"},
    {7, 10, 99, Where::Anywhere, "Deego", "Long walk across the desert,\npartner. Best get going."},
    {7, 10, 99, Where::Anywhere, "Zegram", "No ship can take us there.\nThe desert's on foot, kid."},
    {7, 10, 99, Where::Anywhere, "Zegram", "No ship can take us there.\nThe desert's on foot."},
    {7, 10, 99, Where::Anywhere, "Jupis", "Ruins in the desert? Hmph.\nWalking it is, then."},
    {7, 10, 99, Where::Anywhere, "Lilika", "The ruins lie across the\nsands. We walk."},
    // 8: a Key Piece still hidden on this planet.
    {8, -1, 99, Where::Anywhere, "Kisala", "There's still a Key Piece on\nthis planet! Let's find it\nbefore we go."},
    {8, -1, 99, Where::Anywhere, "Zegram", "We're not done. This planet\nstill has its Key Piece."},
    {8, -1, 99, Where::Anywhere, "Lilika", "A Key Piece still lies hidden\non this world. Let us find\nit first."},
    // 9,30: a puzzle seals the way; the labyrinth.
    {9, 30, 39, Where::Anywhere, "Kisala", "There's a puzzle sealing the\nway! Let's work it out\ntogether."},
    {9, 30, 39, Where::Anywhere, "Jupis", "A puzzle? Finally, something\nworthy of my mind. We stay."},
    {9, 30, 39, Where::Anywhere, "Steve", "The labyrinth will not solve\nitself, I'm afraid."},
    {9, 30, 39, Where::Anywhere, "Deego", "Long way down this labyrinth,\npartner. Let's keep going."},
    // 9,50 and 10,10: the Kuje Desert, on Rosa.
    {9, 50, 99, Where::Anywhere, "Lilika", "Grief is a heavy thing to\ncarry alone. We stay, and\ncross the desert with him."},
    {9, 50, 99, Where::Anywhere, "Kisala", "The Kuje Desert sounds scary,\nbut it's here on Rosa that\nwe're needed."},
    {9, 50, 99, Where::Anywhere, "Deego", "The Kuje Desert's right here\non Rosa, partner. That's\nwhere we're headed."},
    {10, 10, 19, Where::Anywhere, "Lilika", "Grief is a heavy thing to\ncarry alone. We stay, and\ncross the desert with him."},
    {10, 10, 19, Where::Anywhere, "Kisala", "The Kuje Desert sounds scary,\nbut it's here on Rosa that\nwe're needed."},
    {10, 10, 19, Where::Anywhere, "Deego", "The Kuje Desert's right here\non Rosa, partner. That's\nwhere we're headed."},
    // 10,20: a village in the Kuje Desert.
    {10, 20, 29, Where::Anywhere, "Kisala", "A village, out here in the\ndesert? Let's look around!"},
    {10, 20, 29, Where::Anywhere, "Lilika", "This village holds answers.\nWe do not leave yet."},
    {10, 20, 29, Where::Anywhere, "Deego", "Funny place for a village,\npartner. Let's see who lives\nhere."},
    {10, 20, 29, Where::Anywhere, "Steve", "A village in the Kuje Desert!\nMost curious. Let us explore."},
    // 11,10: Eden is Mariglenn; to strike down Mother (Dah, 2026-12-13: chapter 11 step 10
    // still, in the forest gathering the Drigellum after Kisala's father's fight; the story
    // keeps the party there). True before that fight and after it, so no Drigellum yet.
    {11, 10, 99, Where::Anywhere, "Kisala", "We can't leave Eden yet,\nJaster. Not while Mother is\nstill out there."},
    {11, 10, 99, Where::Anywhere, "Kisala", "We can't leave Eden yet. Not\nwhile Mother is still out\nthere."},
    {11, 10, 99, Where::Anywhere, "Zegram", "Not yet, kid. Mother's still\nout there, and we finish\nthis."},
    {11, 10, 99, Where::Anywhere, "Zegram", "Not yet. Mother's still out\nthere, and we finish this."},
    {11, 10, 99, Where::Anywhere, "Lilika", "Mariglenn needs us. We will\nnot leave while Mother lives."},
    {11, 10, 99, Where::Anywhere, "Simon", "Leave Mariglenn now? Not with\nMother still around!"},
    {11, 10, 99, Where::Anywhere, "Steve", "I'm afraid our business on\nMariglenn is far from done."},
    {11, 10, 99, Where::Anywhere, "Jupis", "Leave Mariglenn before Mother\nis dealt with? Illogical."},
    {11, 10, 99, Where::Anywhere, "Deego", "Easy, partner. Mother's still\nout there. We stay put."},
    // 12,10: the Drigellums for a sword; Gulza Sanctuary.
    {12, 10, 19, Where::Anywhere, "Kisala", "My father believed in us. We\ngather the Drigellum first."},
    {12, 10, 19, Where::Anywhere, "Zegram", "This forest still owes us\nsome Drigellum. Not yet, kid."},
    {12, 10, 19, Where::Anywhere, "Zegram", "This forest still owes us\nsome Drigellum. Not yet."},
    {12, 10, 19, Where::Anywhere, "Lilika", "We cannot leave while the\nDrigellum are still out\nthere."},
    {12, 10, 19, Where::Anywhere, "Simon", "No leaving yet! We've still\ngot Drigellum to find!"},
    {12, 10, 19, Where::Anywhere, "Steve", "I'm afraid the Drigellum\nmust be gathered first."},
    {12, 10, 19, Where::Anywhere, "Jupis", "Leave before the Drigellum\nare gathered? Illogical."},
    {12, 10, 19, Where::Anywhere, "Deego", "Easy, partner. Those\nDrigellum won't gather\nthemselves."},
    // 12,20: deeper into Gulza Sanctuary.
    {12, 20, 29, Where::Anywhere, "Kisala", "There are more Drigellum\ndeeper in the Sanctuary.\nLet's keep going!"},
    {12, 20, 29, Where::Anywhere, "Zegram", "Deeper into Gulza, then.\nStay sharp."},
    {12, 20, 29, Where::Anywhere, "Jupis", "Deeper into the Sanctuary.\nThe sword won't forge itself."},
    {12, 20, 29, Where::Anywhere, "Deego", "Deeper we go, partner. Those\nDrigellum are down there."},
    // 12,30: Mother's attack, and a rescue; the rest of the Drigellum.
    {12, 30, 99, Where::Anywhere, "Kisala", "Not before we have every\nDrigellum. Everyone's\ncounting on us."},
    {12, 30, 99, Where::Anywhere, "Simon", "That was too close! Let's\ngrab the rest of those\nDrigellum."},
    {12, 30, 99, Where::Anywhere, "Steve", "We owe our rescuers a great\ndeal. Let us finish the task."},
    {12, 30, 99, Where::Anywhere, "Lilika", "Mother nearly had us. We\nfinish this, then we go."},
    // 13,10: every Drigellum; to Yuvan at the sanctuary's entrance.
    {13, 10, 19, Where::Anywhere, "Kisala", "We have every Drigellum!\nLet's take them to Yuvan at\nthe entrance."},
    {13, 10, 19, Where::Anywhere, "Zegram", "Got them all. Yuvan's waiting\nat the entrance, kid."},
    {13, 10, 19, Where::Anywhere, "Zegram", "Got them all. Yuvan's waiting\nat the entrance."},
    {13, 10, 19, Where::Anywhere, "Jupis", "Every Drigellum, as planned.\nNow to Yuvan."},
    {13, 10, 19, Where::Anywhere, "Deego", "That's all of 'em, partner.\nYuvan's waiting up top."},
    // 13,20: the sword forged; Mother's lair.
    {13, 20, 99, Where::Anywhere, "Kisala", "Mother's lair is right here on\nMariglenn. We finish this\ntogether."},
    {13, 20, 99, Where::Anywhere, "Deego", "We've come a long way,\npartner. Mother's here, and\nso are we."},
    // Any time
    {0, 0, 99, Where::Anywhere, "Kisala", "We can't leave yet, Jaster!\nThere's still something we\nhave to do here."},
    {0, 0, 99, Where::Anywhere, "Kisala", "We can't leave yet! There's\nstill something we have to do\nhere."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Nobody's leaving yet, kid.\nFinish what you started."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Nobody's leaving yet. Let's\nfinish what we started."},
    {0, 0, 99, Where::Anywhere, "Jaster", "Not yet. We came here for a\nreason, and we're not done."},
    {0, 0, 99, Where::Anywhere, "Lilika", "A warrior does not leave a\ntask half done. We stay."},
    {0, 0, 99, Where::Anywhere, "Simon", "Leave now? Not a chance! We've\nstill got a job to do here."},
    {0, 0, 99, Where::Anywhere, "Steve", "I'm afraid we cannot leave\njust yet. There is work left\nto do here."},
    {0, 0, 99, Where::Anywhere, "Jupis", "Abandon unfinished work?\nHmph. Not on my watch."},
    {0, 0, 99, Where::Anywhere, "Deego", "Not yet, partner. We've still\ngot things to do here."},
    {0, 0, 99, Where::Anywhere, "", "We can't leave right now.\nThere's still something to do."},
};

// The ship's course is set: the helm would not open the galaxy map now but take the ship
// where the story sends it, so no planet can be picked here. Where to is not said.
constexpr Line kCourseSet[] = {
    {0, 0, 99, Where::Anywhere, "Kisala", "Jaster, the ship already has\nsomewhere to be! Let's go\nsee at the helm."},
    {0, 0, 99, Where::Anywhere, "Kisala", "The ship already has\nsomewhere to be! Let's go\nsee at the helm."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Ship's already got a heading,\nkid. Take it up at the helm."},
    {0, 0, 99, Where::Anywhere, "Zegram", "Ship's already got a heading.\nTake it up at the helm."},
    {0, 0, 99, Where::Anywhere, "Jaster", "Looks like the ship already\nhas a heading. Let's see the\nhelm."},
    {0, 0, 99, Where::Anywhere, "Lilika", "Our course is already set.\nThe helm will tell us more."},
    {0, 0, 99, Where::Anywhere, "Simon", "Course is already laid in!\nLet's get up to the helm!"},
    {0, 0, 99, Where::Anywhere, "Steve", "The ship has a course set\nalready. We are needed at\nthe helm, I believe."},
    {0, 0, 99, Where::Anywhere, "Jupis", "A course is already set.\nPicking another here is\npointless. The helm, then."},
    {0, 0, 99, Where::Anywhere, "Deego", "Ship's got a heading already,\npartner. Let's see the helm."},
    {0, 0, 99, Where::Anywhere, "", "The ship already has a course\nset. Let's go to the helm."},
};
