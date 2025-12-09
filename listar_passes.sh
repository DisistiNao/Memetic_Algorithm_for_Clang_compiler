#!/bin/bash
set -e

if [ $# -ne 1 ]; then
  echo "Uso: $0 arquivo.c"
  exit 1
fi

SRC="$1"
basename=$(basename "$SRC" .c)

mkdir -p bc o1 o2 o3 execs output

echo "Compilando $SRC para LLVM bitcode..."
clang -O0 -c -emit-llvm "$SRC" -o "bc/${basename}.bc"

# echo "Gerando pipelines default O1, O2 e O3..."
opt --passes='default<O1>' --print-pipeline-passes "bc/${basename}.bc" > "o1/${basename}.txt"
opt --passes='default<O2>' --print-pipeline-passes "bc/${basename}.bc" > "o2/${basename}.txt"
opt --passes='default<O3>' --print-pipeline-passes "bc/${basename}.bc" > "o3/${basename}.txt"

# echo "Executando script Python para gerar 10 pipelines customizados..."
# mapfile -t PIPELINES < <(python3 gerar_pipelines.py "$basename")

# RUN=1
# for PASSES in "${PIPELINES[@]}"; do
#   echo "Pipeline #$RUN: $PASSES"

#   PASSES_ATUAL="$PASSES"
#   while true; do
#     # Tenta rodar o opt
#     if opt --passes="$PASSES_ATUAL" "bc/${basename}.bc" -S -o "bc/${basename}_run${RUN}.bc"; then
#       # Sucesso: compila e mede perf
#       clang "bc/${basename}_run${RUN}.bc" -o "execs/${basename}_run${RUN}"
#       perf stat -o "output/${basename}_run${RUN}.txt" "./execs/${basename}_run${RUN}"
#       break
#     else
#       # Falhou: remover último passe da lista e tentar de novo
#       echo "Falha no pipeline, removendo último passe e tentando novamente..."

#       # Converte a string em array pelo separador ','
#       IFS=',' read -r -a passes_array <<< "$PASSES_ATUAL"
#       unset 'passes_array[-1]'  # Remove o último passe

#       if [ ${#passes_array[@]} -eq 0 ]; then
#         echo "Pipeline ficou vazio após remover passes. Pulando pipeline #$RUN."
#         break
#       fi

#       # Reconstrói a string de passes
#       PASSES_ATUAL=$(IFS=, ; echo "${passes_array[*]}")
#     fi
#   done

#   ((RUN++))
# done

# echo "Performance salva em output/${basename}_runN.txt para N=1..10"
# echo "Resumo simplificado (tempo do usuário e do sistema):"
# for i in $(seq 1 10); do
#   echo "--- Run $i ---"
#   grep "time elapsed" "output/${basename}_run${i}.txt" || echo "Nenhuma saída para o run $i"
# done