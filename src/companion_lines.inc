// Who says what, when: the story's chapter and the steps it goes for (first, last; the keys
// of the game's loading recaps, rc\param\purpose\loading_2; chapter 8 has no steps, -1),
// the character, the words. Three lines of at most 30 letters (longer ones reach the corner
// map's place). A line that says "Jaster" or "kid" is only for Jaster. Chapter 0: any time;
// every character has one that names nobody.
//
// NO SPOILERS (Dah, 2026-12-12): Travel waits exactly when a scene is about to play, and a
// step may be set before its own scene has. So a line tells only what the recap of an
// EARLIER step told (the last number is that recap), never its own step's. In doubt, leave
// the step out: the any-time lines serve.

// Travel waits for the helm.
constexpr Line kHelm[] = {
    {4, 30, 30, "Kisala", "We still need that visa,\nJaster! Let's stop by the\nhelm before we fly off."}, // 4,10
    {4, 30, 30, "Zegram", "No visa, no flying far. Back\nto the ship, and see the\nhelm first."}, // 4,10
    {5, 10, 20, "Kisala", "We can't go far without that\nvisa. Let's check in at the\nhelm first, okay?"}, // 4,10
    {6, 10, 10, "Kisala", "A whole factory of our own!\nCome on, let's tell everyone\nat the helm first."}, // 5,30
    {6, 30, 30, "Kisala", "Papa's finally awake! He'll be\nwaiting at the helm. Let's go\nand see him first."}, // 6,20
    {6, 30, 30, "Steve", "The captain is awake at last!\nIt would be most improper not\nto see the helm first."}, // 6,20
    {6, 30, 30, "Simon", "The cap'n's up and about! Best\nshow our faces at the helm\nbefore we go anywhere."}, // 6,20
    {7, 0, 99, "Kisala", "I'm worried about Angela...\nLet's talk it over at the\nhelm before we go."}, // 6,50
    {7, 0, 99, "Jupis", "The tablet is gone, and you\nwant to fly off blind? The\nhelm first. Hmph."}, // 6,50
    {8, -1, 99, "Kisala", "I'm still finding sand in my\nboots! Let's stop by the helm\nbefore we go."}, // 7,10
    {8, -1, 99, "Zegram", "Enough sand for one lifetime.\nBack to the ship, and see the\nhelm first."}, // 7,10
    {8, -1, 99, "Lilika", "The desert tested us all. Let\nus return to the ship and see\nthe helm first."}, // 7,10
    {10, 10, 10, "Lilika", "Grief is a heavy thing to\ncarry alone. Come back to the\nhelm with us first."}, // 9,50
    {10, 10, 20, "Kisala", "The Kuje Desert sounds scary.\nLet's get ready at the helm\nbefore we go."}, // 9,50
    {10, 10, 20, "Deego", "Nobody walks into the Kuje\nDesert unprepared. Let's see\nthe helm first."}, // 9,50
    {12, 20, 30, "Kisala", "My father believed in us. So\nlet's do this right, and see\nthe helm first."}, // 12,10
    {13, 0, 99, "Kisala", "Whatever comes next, we face\nit together. Let's see the\nhelm first."},
    {13, 0, 99, "Deego", "We've come a long way,\npartner. Let's drop by the\nhelm before we go."},
    // Any time
    {0, 0, 99, "Kisala", "Wait, Jaster! Let's go back to\nthe Dorgenark first. We should\ncheck in at the helm."},
    {0, 0, 99, "Zegram", "Not so fast, kid. Back to the\nDorgenark, and see to the\nhelm first."},
    {0, 0, 99, "Jaster", "Hold on. Let's head back to\nthe Dorgenark and check in at\nthe helm first."},
    {0, 0, 99, "Kisala", "Wait! Let's go back to the\nDorgenark first and check in\nat the helm."},
    {0, 0, 99, "Zegram", "Not so fast. Back to the\nDorgenark, and see to the\nhelm first."},
    {0, 0, 99, "Lilika", "Hold. We should return to the\nDorgenark and stop by the\nhelm first."},
    {0, 0, 99, "Simon", "Whoa there! Back to the\nDorgenark first. They'll be\nwaiting at the helm!"},
    {0, 0, 99, "Steve", "If I may, we really ought to\nstop by the Dorgenark's helm\nbefore we depart."},
    {0, 0, 99, "Jupis", "Leaving without checking the\nhelm? Illogical. Back to the\nDorgenark first."},
    {0, 0, 99, "Deego", "Easy, partner. Let's drop by\nthe Dorgenark's helm before\nwe head off."},
    {0, 0, 99, "", "Let's go back to the Dorgenark\nand stop by the helm first."},
};

// No Travel here yet.
constexpr Line kNotNow[] = {
    {2, 30, 40, "Simon", "The ship's in no shape to fly!\nNo booster oil till we find\nsome Fire Fruit."}, // 2,20
    {2, 30, 40, "Steve", "I regret to say the ship can't\nfly. We need Fire Fruit for\nthe booster oil."}, // 2,20
    {2, 30, 40, "Zegram", "Ship's going nowhere, kid.\nFind that Fire Fruit first."}, // 2,20
    {2, 30, 40, "Kisala", "The ship can't fly like this!\nWe have to find that Fire\nFruit first."}, // 2,20
    {3, 20, 20, "Kisala", "We can't leave, not with the\nwhole village so ill. Let's\nask around some more."}, // 3,10
    {3, 30, 40, "Kisala", "Leave? Now? Jaster, Miri needs\nus! We have to reach her in\ntime!"}, // 3,20
    {3, 30, 40, "Lilika", "My sister's life hangs on us.\nI will not leave this place."}, // 3,20
    {3, 30, 40, "Zegram", "Can't fly yet anyway. Do what\nyou came to do, and make it\nquick."},
    {4, 30, 30, "Kisala", "We still don't have our visa.\nWe can't go anywhere without\nit!"}, // 4,10
    {5, 10, 20, "Kisala", "We still don't have our visa.\nWe can't go anywhere without\nit!"}, // 4,10
    {6, 40, 40, "Kisala", "We came for the Great Tablet!\nPapa's counting on us."}, // 6,30
    {7, 0, 99, "Kisala", "Somebody has the Great Tablet.\nWe can't turn back now!"}, // 6,50
    {12, 20, 30, "Kisala", "Not before we have every\nDrigellum. Everyone's\ncounting on us."}, // 12,10
    {13, 0, 99, "Kisala", "We've come this far. Let's see\nit through, together."},
    // Any time
    {0, 0, 99, "Kisala", "We can't leave yet, Jaster!\nThere's still something we\nhave to do."},
    {0, 0, 99, "Zegram", "Nobody's leaving yet, kid.\nFinish what you started."},
    {0, 0, 99, "Jaster", "Not yet. There's still\nsomething we have to do here."},
    {0, 0, 99, "Kisala", "We can't leave yet! There's\nstill something we have to do."},
    {0, 0, 99, "Zegram", "Nobody's leaving yet. Let's\nfinish what we started."},
    {0, 0, 99, "Lilika", "We cannot leave now. Our work\nhere is not finished."},
    {0, 0, 99, "Simon", "Leave now? Not a chance! We've\nstill got a job to do here."},
    {0, 0, 99, "Steve", "I'm afraid we cannot leave\njust yet. There is work left\nto do here."},
    {0, 0, 99, "Jupis", "Leaving with the job half\ndone? I think not."},
    {0, 0, 99, "Deego", "Not yet, partner. We've still\ngot things to do here."},
    {0, 0, 99, "", "We can't leave right now.\nThere's still something to do."},
};
