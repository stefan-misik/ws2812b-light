COMPOSE = python compose.py

SONGS =  \
    silent_night  \
    jingle_bells  \
    deck_the_halls  \
    joy_to_the_world  \
    hark_the_herald_angels_sing

SONGS_INC = $(addsuffix .inc,$(SONGS))

all: $(SONGS_INC)

clean:
	$(RM) $(SONGS_INC)

%.inc: %.tune
	$(COMPOSE) $< -o $@

.PHONY: all clean