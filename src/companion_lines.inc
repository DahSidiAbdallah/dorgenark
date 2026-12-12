// Who says what, when: the story's chapter and the steps it goes for (first, last; the keys
// of the game's loading recaps, rc\param\purpose\loading_2; chapter 8 has no steps, -1),
// the character, the words.
// Three lines of at most 30 letters (longer ones reach the corner map's place). A line that
// says "Jaster" or "kid" is only for Jaster. Nothing here tells more than the recap of that
// step has told already. Chapter 0: any time; every character has one that names nobody.

// Travel waits for the helm.
constexpr Line kHelm[] = {
    // 4-5, Zerard: the visa, the prison, Jupis in the factory
    {4, 10, 10, "Zegram", "No visa, no flying, kid. Back\nto the ship. They'll want us\nat the helm."},
    {4, 10, 10, "Kisala", "We still need that visa,\nJaster! Let's stop by the\nhelm before we fly off."},
    {4, 20, 30, "Zegram", "Half of Zerard wants us locked\nup. Back to the ship, and see\nthe helm first."},
    {4, 20, 30, "Kisala", "After that awful prison? Let's\ngo home to the Dorgenark and\nsee the helm first."},
    {5, 10, 20, "Kisala", "We can't go far without that\nvisa. Let's check in at the\nhelm first, okay?"},
    {5, 30, 30, "Kisala", "A whole factory of our own!\nCome on, let's tell everyone\nat the helm first."},
    // 6, the captain wakes, Vedan
    {6, 10, 10, "Jupis", "Hmph. My first day aboard and\nno one checks the helm? Go\nthere first. Amateurs."},
    {6, 20, 30, "Kisala", "Papa's finally awake! He'll be\nwaiting at the helm. Let's go\nand see him first."},
    {6, 20, 30, "Steve", "The captain is awake at last!\nIt would be most improper not\nto see the helm first."},
    {6, 20, 30, "Simon", "The cap'n's up and about! Best\nshow our faces at the helm\nbefore we go anywhere."},
    {6, 40, 50, "Deego", "I'm through with this town.\nBut let's swing by the helm\nbefore we head out."},
    {6, 40, 50, "Kisala", "I'm worried about Angela...\nLet's talk it over at the\nhelm before we go."},
    // 7, after the Great Tablet
    {7, 0, 99, "Jupis", "Daytron has the tablet, and\nyou want to fly off blind?\nThe helm first. Hmph."},
    {7, 0, 99, "Kisala", "Daytron has the Great Tablet!\nLet's plan this at the helm\nbefore we chase them."},
    // 8, the three Key Pieces
    {8, -1, 99, "Kisala", "Those Key Pieces won't find\nthemselves! Let's plan at the\nhelm first."},
    {8, -1, 99, "Zegram", "Valkog's people want those Key\nPieces too. Set the course at\nthe helm first."},
    {8, -1, 99, "Lilika", "The ancient kings guard their\nKey Pieces well. We should\nprepare at the helm first."},
    // 9, the pieces united, Zegram gone, the labyrinth, Raul
    {9, 10, 10, "Kisala", "We've got all the Key Pieces!\nPapa has to see them. To the\nhelm first!"},
    {9, 10, 10, "Zegram", "All the Key Pieces, eh? The\ncaptain will want a look. Get\nus to the helm."},
    {9, 10, 10, "Steve", "All of the Key Pieces! The\ncaptain must hear of it at\nthe helm at once."},
    {9, 20, 20, "Kisala", "How could Zegram do this...?\nLet's get to the helm. We\nhave to go after him!"},
    {9, 20, 20, "Deego", "Zegram played us all. We'll\nsettle it. The helm first,\nthen we go get him."},
    {9, 20, 20, "Lilika", "A traitor among us... He will\nanswer for it. To the helm,\nand then after him."},
    {9, 30, 40, "Jupis", "That robot lacks one part, and\nI dislike unfinished work. To\nthe helm, then."},
    {9, 30, 40, "Kisala", "That robot knew who I was...\nLet's stop by the helm and\nthink this through."},
    {9, 50, 50, "Kisala", "Jaster... about Father Raul.\nLet's go back to the ship.\nEveryone's at the helm."},
    {9, 50, 50, "Lilika", "Grief is a heavy thing to\ncarry alone. Come back to the\nhelm with us first."},
    // 10, the Kuje Desert
    {10, 0, 20, "Kisala", "The Kuje Desert sounds scary.\nLet's get ready at the helm\nbefore we go."},
    {10, 0, 20, "Deego", "Nobody walks into the Kuje\nDesert unprepared. Let's see\nthe helm first."},
    {10, 30, 30, "Kisala", "Eden is waiting for us,\nJaster! Let's tell everyone\nat the helm first."},
    {10, 30, 30, "Simon", "Eden at last! Don't you dare\ngo without stopping by the\nhelm first!"},
    // 11-13, Mariglenn, the Drigellums, Mother
    {11, 0, 99, "Kisala", "This is where I was born...\nIt's a lot. Can we stop by\nthe helm first?"},
    {12, 10, 30, "Kisala", "My father believed in us. So\nlet's do this right, and see\nthe helm first."},
    {12, 10, 30, "Lilika", "Our hearts will be tested. Let\nus gather at the helm before\nwe go further."},
    {13, 0, 99, "Kisala", "We end this together, Jaster.\nLet's see everyone at the\nhelm one more time."},
    {13, 0, 99, "Deego", "One last fight, partner. Say\nyour piece at the helm before\nwe go."},
    {13, 0, 99, "Jupis", "I calculated our odds. Do not\nask. Just stop by the helm\nbefore we go."},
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
    // 2-3, Juraika: the Fire Fruit, Miri
    {2, 20, 40, "Simon", "The ship's in no shape to fly!\nNo booster oil till we find\nsome Fire Fruit."},
    {2, 20, 40, "Steve", "I regret to say the ship can't\nfly. We need Fire Fruit for\nthe booster oil."},
    {2, 20, 40, "Zegram", "Ship's going nowhere, kid.\nFind that Fire Fruit first."},
    {2, 20, 40, "Kisala", "The ship can't fly like this!\nWe have to find that Fire\nFruit first."},
    {3, 10, 10, "Kisala", "We can't leave, not with the\nwhole village so ill. Let's\nask around some more."},
    {3, 20, 50, "Kisala", "Leave? Now? Jaster, Miri needs\nus! We have to reach her in\ntime!"},
    {3, 20, 50, "Lilika", "My sister's life hangs on us.\nI will not leave this place."},
    {3, 20, 50, "Zegram", "Can't fly yet anyway. Do what\nyou came to do, and make it\nquick."},
    // 4-5, Zerard
    {4, 10, 10, "Kisala", "Not without a visa! We have to\nvisit the Galaxy Corporation\nfirst."},
    {4, 20, 20, "Zegram", "First we get out of this\nprison, kid. Then we talk\nabout leaving."},
    {4, 20, 20, "Kisala", "We have to get out of this\nprison before we can go\nanywhere!"},
    {4, 30, 30, "Kisala", "We still don't have our visa.\nBack to the Galaxy Corporation\nfirst!"},
    {5, 10, 20, "Kisala", "No visa until we've caught\nJupis. Come on, let's find\nhim!"},
    {5, 10, 20, "Zegram", "That hacker stands between us\nand the visa. Find him first."},
    // 6-7
    {6, 40, 50, "Deego", "Not yet. I've got old business\nto settle in this town."},
    {6, 40, 50, "Kisala", "The Great Tablet comes first!\nWe can't go home without it."},
    {7, 0, 99, "Kisala", "Daytron still has the tablet.\nWe can't turn back now!"},
    // 9-13
    {9, 20, 20, "Kisala", "Not until we've caught up with\nZegram. I want to hear it\nfrom him!"},
    {9, 30, 40, "Jupis", "Leave with a puzzle unsolved?\nOut of the question."},
    {10, 10, 20, "Kisala", "The answer's somewhere in this\ndesert. We can't turn back\nnow."},
    {12, 10, 30, "Kisala", "Not before we have every\nDrigellum. Everyone's\ncounting on us."},
    {13, 0, 99, "Kisala", "There's no turning back now.\nWe finish this, together."},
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
