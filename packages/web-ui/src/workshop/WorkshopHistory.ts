export class WorkshopHistory<T> {
  private undoStack: string[] = [];
  private redoStack: string[] = [];
  private readonly maxDepth: number;

  constructor(maxDepth = 100) {
    this.maxDepth = maxDepth;
  }

  clear(initial?: T): void {
    this.undoStack = [];
    this.redoStack = [];
    if (initial !== undefined) {
      this.undoStack.push(JSON.stringify(initial));
    }
  }

  push(snapshot: T): void {
    const serialized = JSON.stringify(snapshot);
    if (this.undoStack.length > 0 && this.undoStack[this.undoStack.length - 1] === serialized) {
      return;
    }
    this.undoStack.push(serialized);
    if (this.undoStack.length > this.maxDepth) {
      this.undoStack.shift();
    }
    this.redoStack = [];
  }

  canUndo(): boolean {
    return this.undoStack.length > 1;
  }

  canRedo(): boolean {
    return this.redoStack.length > 0;
  }

  undo(): T | null {
    if (!this.canUndo()) return null;
    const current = this.undoStack.pop()!;
    this.redoStack.push(current);
    return JSON.parse(this.undoStack[this.undoStack.length - 1]) as T;
  }

  redo(): T | null {
    if (!this.canRedo()) return null;
    const next = this.redoStack.pop()!;
    this.undoStack.push(next);
    return JSON.parse(next) as T;
  }
}
