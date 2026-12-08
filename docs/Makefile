.PHONY: all clean
all: rpz.pdf rpz-full.pdf

sources := $(wildcard *.tex schemes/*.tex images/*) ../kernel/netrx_monitor.c ../include/rx_account.h
rpz.pdf rpz-full.pdf: listings/rx_account.h listings/netrx_monitor.c
rpz.pdf rpz-full.pdf: %.pdf: %.tex $(sources)
	xelatex -interaction=nonstopmode -halt-on-error $<
	xelatex -interaction=nonstopmode -halt-on-error $<

listings/rx_account.h: ../include/rx_account.h
	mkdir -p $(@D)
	cp $< $@

listings/netrx_monitor.c: ../kernel/netrx_monitor.c
	mkdir -p $(@D)
	cp $< $@

clean:
	rm -f *.aux *.log *.out *.toc *.lol missfont.log
