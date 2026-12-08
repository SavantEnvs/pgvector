# syntax=docker/dockerfile:1.7
#
# Commit image for pgvector (vector / halfvec / sparsevec types for PostgreSQL).
# Build (from the repo root):
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile --build-arg COMMIT=$(git rev-parse HEAD) -t pgvector .
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
ARG SOURCE_DATE_EPOCH
ARG SANITIZER_FLAGS
ARG COVERAGE_FLAGS=
ARG MAYHEM_JOBS=

# PostgreSQL 17 (the Debian 13 server version): the server headers + pg_config the extension compiles
# against, and the server + IPC::Run that upstream's own suites (`make installcheck`,
# `make prove_installcheck`) run against, as in upstream's .github/workflows/build.yml. build.sh
# installs vector.so, its SQL scripts and headers into PostgreSQL's dirs, so those belong to mayhem.
USER root
RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
    apt-get update && apt-get install -yq --no-install-recommends postgresql-server-dev-17 \
      postgresql-17 libipc-run-perl \
 && rm -rf /var/lib/apt/lists/* \
 && mkdir -p "$(pg_config --includedir-server)/extension/vector" \
 && chown -R mayhem:mayhem "$(pg_config --pkglibdir)" "$(pg_config --sharedir)/extension" \
      "$(pg_config --includedir-server)/extension/vector"

USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
