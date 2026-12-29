# Helping with DS Medic

Thank you for looking in. What helps the most is hearing how DS Medic does on your console.

## Something is wrong, or you have an idea

[Open an issue](https://github.com/snakeyfr/DSMedic/issues/new/choose), use **Send Feedback** in
the app, or write it on the [website](https://dsmedic.excellent-lavender.workers.dev/feedback), where
you need no account. What people find on their own consoles gets fixed first. Please say:

* which console you have, and how you start DS Medic: from TWiLight Menu++, Unlaunch or a flashcart
* the version of DS Medic
* the DS Medic ID, which is under **More > Settings > Unlocked features > Serial number and ID**. With it, the reports
  that your console sent can be found
* what it said, and what you expected

The report that DS Medic saves on your card (`DSMedic/DSMedic_Report.txt`) has most of this. Serial
numbers and network names are hidden in it, unless you chose Show IDs. Please do not post those.

## You would like to try new things first

[Ask to be a tester](https://dsmedic.excellent-lavender.workers.dev/tester). You get new tools and versions before everybody
else, and say how they do on your console.

## A translation sounds wrong

The French, German, Italian and Spanish texts were made with the help of AI, so people who speak these languages will
find things to improve. [lang/README.md](lang/README.md) says how, also without building anything.

## "This was made with AI"

Yes, with its help, and DS Medic says so itself.
[This page](https://dsmedic.excellent-lavender.workers.dev/ai) has how it was made, how it is checked
and what that means for you. If you would rather not use it, that is fine.

Issues here are for things that can be fixed:

* One that shows a mistake in DS Medic is always welcome, however it is put. A mistake is a mistake,
  whoever wrote the code.
* One that is only about AI gets this answer and is closed.
* Insults, whoever they are for, are hidden or reported. That way the helpful reports stay easy to
  find.

## Changing the code

* [src/README.md](src/README.md) is a map of the code, and [BUILDING.md](BUILDING.md) says how to build it.
* `make check-all` runs all the tests. [tests/README.md](tests/README.md) says what they need.
* A fix comes with a test that fails without it.
* You can use AI too. Read what it wrote, test it, and say so.
* No keys, passwords, serial numbers or other private details: everybody can read this.
