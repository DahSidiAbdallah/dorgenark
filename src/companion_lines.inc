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
// NO SPOILERS (Dah, 2026-12-12): Travel waits exactly when a scene is about to play, and a
// step may be set before its own scene has. So a line tells only what the recap of an
// EARLIER step told (the last number is that recap), never its own step's. In doubt, leave
// the step out: the any-time lines serve.

// The helm first: the story moved and the helm hasn't been visited since, so whatever waits
// on the way there (a scene on the deck, a talk at the helm) plays before the ship flies.
constexpr Line kSeeHelm[] = {
    {4, 30, 30, Where::Anywhere, "Kisala", "We still need that visa,\nJaster! Let's stop by the\nhelm before we fly off."}, // 4,10
    {4, 30, 30, Where::Away, "Zegram", "No visa, no flying far. Back\nto the ship, and see the\nhelm first."}, // 4,10
    {5, 10, 20, Where::Anywhere, "Kisala", "We can't go far without that\nvisa. Let's check in at the\nhelm first, okay?"}, // 4,10
    {6, 10, 10, Where::Anywhere, "Kisala", "A whole factory of our own!\nCome on, let's tell everyone\nat the helm first."}, // 5,30
    {6, 30, 30, Where::Anywhere, "Kisala", "Papa's finally awake! He'll be\nwaiting at the helm. Let's go\nand see him first."}, // 6,20
    {6, 30, 30, Where::Anywhere, "Steve", "The captain is awake at last!\nIt would be most improper not\nto see the helm first."}, // 6,20
    {6, 30, 30, Where::Anywhere, "Simon", "The cap'n's up and about! Best\nshow our faces at the helm\nbefore we go anywhere."}, // 6,20
    {7, 0, 99, Where::Anywhere, "Kisala", "I'm worried about Angela...\nLet's talk it over at the\nhelm before we go."}, // 6,50
    {7, 0, 99, Where::Anywhere, "Jupis", "The tablet is gone, and you\nwant to fly off blind? The\nhelm first. Hmph."}, // 6,50
    {8, -1, 99, Where::Anywhere, "Kisala", "I'm still finding sand in my\nboots! Let's stop by the helm\nbefore we go."}, // 7,10
    {8, -1, 99, Where::Away, "Zegram", "Enough sand for one lifetime.\nBack to the ship, and see the\nhelm first."}, // 7,10
    {8, -1, 99, Where::Away, "Lilika", "The desert tested us all. Let\nus return to the ship and see\nthe helm first."}, // 7,10
    {10, 10, 10, Where::Anywhere, "Lilika", "Grief is a heavy thing to\ncarry alone. Come to the helm\nwith us first."}, // 9,50
    {10, 10, 20, Where::Anywhere, "Kisala", "The Kuje Desert sounds scary.\nLet's get ready at the helm\nbefore we go."}, // 9,50
    {10, 10, 20, Where::Anywhere, "Deego", "Nobody walks into the Kuje\nDesert unprepared. Let's see\nthe helm first."}, // 9,50
    {12, 20, 30, Where::Anywhere, "Kisala", "My father believed in us. So\nlet's do this right, and see\nthe helm first."}, // 12,10
    {13, 0, 99, Where::Anywhere, "Kisala", "Whatever comes next, we face\nit together. Let's see the\nhelm first."},
    {13, 0, 99, Where::Anywhere, "Deego", "We've come a long way,\npartner. Let's drop by the\nhelm before we go."},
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

// Stay for now: the story wants the party here. The game's transporters may not teleport,
// or the helm was asked since the story moved and its own story kept the galaxy map closed,
// or the story moved at a step known to keep the party on its planet (kStoryHere in
// travel_talk.h). Every chapter line here is for one of those steps or an earlier recap's.
constexpr Line kStayHere[] = {
    {2, 30, 40, Where::Anywhere, "Simon", "The ship's in no shape to fly!\nNo booster oil till we find\nsome Fire Fruit."}, // 2,20
    {2, 30, 40, Where::Anywhere, "Steve", "I regret to say the ship can't\nfly. We need Fire Fruit for\nthe booster oil."}, // 2,20
    {2, 30, 40, Where::Anywhere, "Zegram", "Ship's going nowhere, kid.\nFind that Fire Fruit first."}, // 2,20
    {2, 30, 40, Where::Anywhere, "Kisala", "The ship can't fly like this!\nWe have to find that Fire\nFruit first."}, // 2,20
    {3, 20, 20, Where::Anywhere, "Kisala", "We can't leave, not with the\nwhole village so ill. Let's\nask around some more."}, // 3,10
    {3, 30, 40, Where::Anywhere, "Kisala", "Leave? Now? Jaster, Miri needs\nus! We have to reach her in\ntime!"}, // 3,20
    {3, 30, 40, Where::Anywhere, "Lilika", "My sister's life hangs on us.\nI will not leave this place."}, // 3,20
    {3, 30, 40, Where::Anywhere, "Zegram", "Can't fly yet anyway. Do what\nyou came to do, and make it\nquick."},
    {4, 30, 30, Where::Anywhere, "Kisala", "We still don't have our visa.\nWe can't go anywhere without\nit!"}, // 4,10
    {5, 10, 20, Where::Anywhere, "Kisala", "We still don't have our visa.\nWe can't go anywhere without\nit!"}, // 4,10
    {6, 40, 40, Where::Anywhere, "Kisala", "We came for the Great Tablet!\nPapa's counting on us."}, // 6,30
    {7, 0, 99, Where::Anywhere, "Kisala", "Somebody has the Great Tablet.\nWe can't turn back now!"}, // 6,50
    // Eden's forest, gathering the Drigellum (Dah, 2026-12-13: chapter 11 step 10 in the
    // game's log, after the fight with Kisala's father; the story keeps the party there).
    {11, 10, 10, Where::Anywhere, "Kisala", "We can't leave Eden yet!\nWe still have to gather\nthe Drigellum."},
    {11, 10, 10, Where::Anywhere, "Zegram", "Not yet, kid. This forest\nstill owes us some\nDrigellum."},
    {11, 10, 10, Where::Anywhere, "Zegram", "Not yet. This forest still\nowes us some Drigellum."},
    {11, 10, 10, Where::Anywhere, "Lilika", "We cannot leave Eden while\nthe Drigellum are still\nout there."},
    {11, 10, 10, Where::Anywhere, "Simon", "No leaving yet! We've still\ngot Drigellum to find!"},
    {11, 10, 10, Where::Anywhere, "Steve", "I'm afraid the Drigellum\nmust be gathered first."},
    {11, 10, 10, Where::Anywhere, "Jupis", "Leave before the Drigellum\nare gathered? Illogical."},
    {11, 10, 10, Where::Anywhere, "Deego", "Easy, partner. Those\nDrigellum won't gather\nthemselves."},
    {12, 20, 30, Where::Anywhere, "Kisala", "Not before we have every\nDrigellum. Everyone's\ncounting on us."}, // 12,10
    {13, 0, 99, Where::Anywhere, "Kisala", "We've come this far. Let's see\nit through, together."},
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
