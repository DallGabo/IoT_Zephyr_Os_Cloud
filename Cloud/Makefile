.PHONY: start stop restart logs status clean

start:
	docker compose up -d

stop:
	docker compose down

restart:
	docker compose down && docker compose up -d

logs:
	docker compose logs -f

status:
	docker compose ps

clean:
	docker compose down -v
